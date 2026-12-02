/* ff_wear_campaign - bit rot, stuck bits and worn-out sectors.
 * Part 1: every one of the 1024 bits of four stored records is flipped, stuck at 0 and stuck at 1 in turn.
 *         A store that does not check a CRC returns wrong data silently; a CRC check rejects it.
 * Part 2: sectors stop erasing after a wear limit. A store that ignores a failed erase loses data;
 *         one that checks the result stops cleanly and keeps everything it acknowledged.
 * Prints FFWEAR... lines. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <devctl.h>
#include "ff_ioctl.h"

#define NREC      4u
#define SLOT      32u
#define NBITS     (NREC * SLOT * 8u)
#define NKEYS     3
#define NPUT      40u
#define HDR_MAGIC 0x41464C46u

static int fd = -1;

static uint32_t crc32_buf(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    size_t i;
    int k;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void make_record(uint32_t key, uint32_t val, uint8_t *o)
{
    uint32_t i;
    put32(o, key); put32(o + 4, val);
    for (i = 0; i < 20; i++) o[8 + i] = (uint8_t)(val * 13u + i * 3u);
    put32(o + 28, crc32_buf(o, 28));
}
static void make_header(uint32_t epoch, uint8_t *o)
{
    put32(o, HDR_MAGIC); put32(o + 4, epoch);
    memset(o + 8, 0xA5, 20);
    put32(o + 28, crc32_buf(o, 28));
}
static int slot_empty(const uint8_t *s) { uint32_t i; for (i = 0; i < SLOT; i++) if (s[i] != 0xFF) return 0; return 1; }
static int slot_crc_ok(const uint8_t *s) { return crc32_buf(s, 28) == le32(s + 28); }
static int dev_none(int cmd) { return devctl(fd, cmd, NULL, 0, NULL); }

static int write_slot(uint32_t sector, uint32_t slot, const uint8_t *b)
{
    if (lseek(fd, (off_t)sector * FF_SECTOR_BYTES + (off_t)slot * SLOT, SEEK_SET) < 0) return -1;
    return write(fd, b, SLOT) == (int)SLOT ? 0 : -1;
}
static int erase_sector(uint32_t s)
{
    ff_erase_t e;
    e.sector = s;
    return devctl(fd, FF_DCMD_ERASE, &e, sizeof(e), NULL) == 0 ? 0 : -1;
}

/* ---------------- part 1: bit rot and stuck bits ---------------- */
/* result: 0 = correct data returned, 1 = damage detected and rejected, 2 = wrong data accepted silently */
static int rot_trial(int use_crc, int fault, uint32_t bit)
{
    uint8_t orig[NREC * SLOT], now[NREC * SLOT], rec[SLOT];
    uint32_t i, off = bit / 8u, b = bit % 8u;
    ff_flip_t fl;
    ff_stuck_t sb;

    dev_none(FF_DCMD_RESET_ALL);
    for (i = 0; i < NREC; i++) {
        make_record(i, 100u + i * 7u, rec);
        memcpy(orig + i * SLOT, rec, SLOT);
        write_slot(0, i, rec);
    }
    if (fault == 0) { fl.offset = off; fl.bit = b; devctl(fd, FF_DCMD_FLIP_BIT, &fl, sizeof(fl), NULL); }
    else { sb.offset = off; sb.bit = b; sb.value = (uint32_t)(fault == 2); devctl(fd, FF_DCMD_STUCK_BIT, &sb, sizeof(sb), NULL); }
    lseek(fd, 0, SEEK_SET);
    if (read(fd, now, sizeof(now)) != (int)sizeof(now)) return 1;
    if (memcmp(now, orig, sizeof(now)) == 0) return 0;               /* the fault changed nothing that is read back */
    if (use_crc) return slot_crc_ok(now + (off / SLOT) * SLOT) ? 2 : 1;
    return (le32(now + (off / SLOT) * SLOT) == le32(orig + (off / SLOT) * SLOT) &&
            le32(now + (off / SLOT) * SLOT + 4) == le32(orig + (off / SLOT) * SLOT + 4)) ? 0 : 2;
}

/* ---------------- part 2: worn-out sectors ---------------- */
typedef struct { uint32_t active, next, epoch; int32_t live[NKEYS]; int check_erase; } store_t;

static int gc(store_t *st)
{
    uint32_t other = 1u - st->active, slot = 1;
    uint8_t h[SLOT], r[SLOT];
    int k;
    st->epoch++;
    if (erase_sector(other) != 0 && st->check_erase) return -1;      /* the naive store carries on regardless */
    for (k = 0; k < NKEYS; k++)
        if (st->live[k] >= 0) { make_record((uint32_t)k, (uint32_t)st->live[k], r); if (write_slot(other, slot++, r) != 0) return -1; }
    make_header(st->epoch, h);
    if (write_slot(other, 0, h) != 0) return -1;
    st->active = other; st->next = slot;
    return 0;
}
static int put(store_t *st, uint32_t key, uint32_t val)
{
    uint8_t r[SLOT];
    if (st->next >= 8u && gc(st) != 0) return -1;
    make_record(key, val, r);
    if (write_slot(st->active, st->next, r) != 0) return -1;
    st->live[key] = (int32_t)val; st->next++;
    return 0;
}
static int recover(int32_t *live)
{
    uint8_t buf[2][8 * SLOT];
    uint32_t sec, i, ep[2] = { 0, 0 };
    int ok[2] = { 0, 0 }, active = -1, k;
    for (k = 0; k < NKEYS; k++) live[k] = -1;
    for (sec = 0; sec < 2; sec++) {
        lseek(fd, (off_t)sec * FF_SECTOR_BYTES, SEEK_SET);
        if (read(fd, buf[sec], sizeof(buf[sec])) != (int)sizeof(buf[sec])) return -1;
        if (slot_crc_ok(buf[sec]) && le32(buf[sec]) == HDR_MAGIC) { ok[sec] = 1; ep[sec] = le32(buf[sec] + 4); }
    }
    if (ok[0] && (!ok[1] || ep[0] >= ep[1])) active = 0; else if (ok[1]) active = 1;
    if (active < 0) return 0;
    for (i = 1; i < 8; i++) {
        const uint8_t *s = buf[active] + i * SLOT;
        if (!slot_empty(s) && slot_crc_ok(s) && le32(s) < NKEYS) live[le32(s)] = (int32_t)le32(s + 4);
    }
    return 0;
}
/* result: 0 ok, 1 acknowledged data lost, 2 wrong data; *acked = updates the store accepted */
static int wear_trial(int check_erase, uint32_t limit, uint32_t *acked_puts)
{
    store_t st;
    ff_wear_t w;
    uint8_t h[SLOT];
    int32_t acked[NKEYS], got[NKEYS], infl_key = -1, infl_val = -1;
    uint32_t i;
    int k;

    dev_none(FF_DCMD_RESET_ALL);
    w.limit = limit;
    devctl(fd, FF_DCMD_WEAR_LIMIT, &w, sizeof(w), NULL);
    memset(&st, 0, sizeof(st));
    st.check_erase = check_erase; st.epoch = 1; st.next = 1;
    for (k = 0; k < NKEYS; k++) { st.live[k] = -1; acked[k] = -1; }
    make_header(1, h);
    write_slot(0, 0, h);
    *acked_puts = 0;
    for (i = 0; i < NPUT; i++) {
        uint32_t key = i % NKEYS, val = 1000u + i * 7u;
        infl_key = (int)key; infl_val = (int32_t)val;
        if (put(&st, key, val) != 0) break;
        acked[key] = (int32_t)val; infl_key = -1; infl_val = -1; (*acked_puts)++;
    }
    if (recover(got) != 0) return 1;
    for (k = 0; k < NKEYS; k++) {
        int ok_infl = (k == infl_key && got[k] == infl_val);
        if (acked[k] >= 0 && got[k] < 0) return 1;
        if (acked[k] >= 0 && got[k] != acked[k] && !ok_infl) return 2;
    }
    return 0;
}

int main(void)
{
    static const char *FT[3] = { "flip", "stuck0", "stuck1" };
    static const char  DN[2] = { 'N', 'C' };       /* N = no CRC check, C = CRC check */
    uint32_t bit, limit, acked;
    uint32_t silent[2] = { 0, 0 }, wearbad[2] = { 0, 0 };
    int d, f;
    static char line[NBITS + 1];

    fd = open(FF_DEV_PATH, O_RDWR);
    if (fd < 0) { printf("FFWEARRESULT|FAIL\n"); return 2; }
    printf("FFWEARCFG|%u|%u|%u\n", NREC, NBITS, NPUT);
    printf("FFWEARDESIGN|N|no integrity check on read\nFFWEARDESIGN|C|CRC checked on read\n");
    for (d = 0; d < 2; d++) {
        for (f = 0; f < 3; f++) {
            for (bit = 0; bit < NBITS; bit++) {
                int r = rot_trial(d == 1, f, bit);
                line[bit] = (char)('0' + r);
                if (r == 2) silent[d]++;
            }
            line[NBITS] = '\0';
            printf("FFWEARBIT|%c|%s|%s\n", DN[d], FT[f], line);
        }
    }
    dev_none(FF_DCMD_RESET_ALL);
    for (d = 0; d < 2; d++) {
        for (limit = 0; limit <= 4; limit++) {
            int r = wear_trial(d == 1, limit, &acked);
            printf("FFWEARWEAR|%c|%u|%d|%u\n", d == 1 ? 'S' : 'U', limit, r, acked);
            if (r != 0) wearbad[d]++;
        }
    }
    dev_none(FF_DCMD_RESET_ALL);
    close(fd);
    printf("FFWEARRESULT|%s\n", (silent[0] > 0 && silent[1] == 0 && wearbad[0] > 0 && wearbad[1] == 0) ? "PASS" : "FAIL");
    return 0;
}
