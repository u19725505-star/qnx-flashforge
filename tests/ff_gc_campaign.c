/* ff_gc_campaign - power cuts inside garbage collection.
 * A tiny key-value store keeps 3 keys in 32-byte records. Each sector holds 7 records, so it fills up
 * every few updates and has to be cleaned: the live records are copied and the old data is erased.
 * That clean-up is where a power cut does the most damage. Three designs are tested:
 *   A  one sector, erase first, then write the live records back
 *   B  two sectors, a "this sector is current" header written FIRST, then the live records
 *   C  two sectors, the header written LAST as the commit point
 * Every write and erase of the workload is cut once per tear pattern. Prints FFGC... lines. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <devctl.h>
#include "ff_ioctl.h"

#define NKEYS    3
#define NPUT     20u
#define NPOST    6u
#define SEEDS    10u
#define CUTMAX   44u
#define SLOT     32u
#define SLOTS    8u            /* slot 0 = header, slots 1..7 = records */
#define HDR_MAGIC 0x41464C46u

enum { D_ERASE_FIRST = 0, D_HEADER_FIRST = 1, D_COMMIT_LAST = 2, NDESIGN = 3 };
enum { RES_OK = 0, RES_LOST = 1, RES_CORRUPT = 2 };

static const char  DNAME[NDESIGN]  = { 'A', 'B', 'C' };
static const char *DTEXT[NDESIGN] = {
    "one sector: erase first, then rewrite the live records",
    "two sectors: header written first, then the live records",
    "two sectors: live records first, header written last (commit)"
};

static int fd = -1;

typedef struct { int d; uint32_t active, next, epoch; int32_t live[NKEYS]; } store_t;
typedef struct { int hdr_ok; uint32_t epoch; int32_t val[NKEYS]; int last_nonempty; } sec_t;
typedef struct {
    int have, cls, phase;
    uint32_t cut, seed, torn_kind, torn_off;
    const char *why;
} fail_t;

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
static int write_record(uint32_t sector, uint32_t slot, uint32_t key, uint32_t val)
{
    uint8_t r[SLOT];
    make_record(key, val, r);
    return write_slot(sector, slot, r);
}
static int write_header(uint32_t sector, uint32_t epoch)
{
    uint8_t h[SLOT];
    make_header(epoch, h);
    return write_slot(sector, 0, h);
}

static int slot_empty(const uint8_t *s) { uint32_t i; for (i = 0; i < SLOT; i++) if (s[i] != 0xFF) return 0; return 1; }
static int slot_crc_ok(const uint8_t *s) { return crc32_buf(s, 28) == le32(s + 28); }

static int load_sector(uint32_t sector, sec_t *out)
{
    uint8_t buf[SLOTS * SLOT];
    uint32_t i;
    int k;
    out->hdr_ok = 0; out->epoch = 0; out->last_nonempty = 0;
    for (k = 0; k < NKEYS; k++) out->val[k] = -1;
    if (lseek(fd, (off_t)sector * FF_SECTOR_BYTES, SEEK_SET) < 0) return -1;
    if (read(fd, buf, sizeof(buf)) != (int)sizeof(buf)) return -1;
    if (!slot_empty(buf)) out->last_nonempty = 0;
    if (slot_crc_ok(buf) && le32(buf) == HDR_MAGIC) { out->hdr_ok = 1; out->epoch = le32(buf + 4); }
    for (i = 1; i < SLOTS; i++) {
        const uint8_t *s = buf + i * SLOT;
        if (slot_empty(s)) continue;
        out->last_nonempty = (int)i;              /* torn slots count: nothing may be written over them */
        if (slot_crc_ok(s) && le32(s) < NKEYS) out->val[le32(s)] = (int32_t)le32(s + 4);
    }
    return 0;
}

/* Rebuild the store from the flash, the way the design would after a restart. */
static int recover(int d, store_t *st)
{
    sec_t s0, s1;
    int k;
    st->d = d;
    for (k = 0; k < NKEYS; k++) st->live[k] = -1;
    if (load_sector(0, &s0) != 0) return -1;
    if (d == D_ERASE_FIRST) {
        st->active = 0; st->epoch = 0;
        st->next = (uint32_t)s0.last_nonempty + 1u;
        if (st->next < 1u) st->next = 1u;
        for (k = 0; k < NKEYS; k++) st->live[k] = s0.val[k];
        return 0;
    }
    if (load_sector(1, &s1) != 0) return -1;
    if (s0.hdr_ok && (!s1.hdr_ok || s0.epoch >= s1.epoch)) {
        st->active = 0; st->epoch = s0.epoch; st->next = (uint32_t)s0.last_nonempty + 1u;
        for (k = 0; k < NKEYS; k++) st->live[k] = s0.val[k];
    } else if (s1.hdr_ok) {
        st->active = 1; st->epoch = s1.epoch; st->next = (uint32_t)s1.last_nonempty + 1u;
        for (k = 0; k < NKEYS; k++) st->live[k] = s1.val[k];
    } else {
        st->active = 0; st->epoch = 0; st->next = 1u;     /* nothing is marked current */
    }
    if (st->next < 1u) st->next = 1u;
    return 0;
}

static int format_store(int d, store_t *st)
{
    int k;
    st->d = d; st->active = 0; st->epoch = 1; st->next = 1;
    for (k = 0; k < NKEYS; k++) st->live[k] = -1;
    if (d != D_ERASE_FIRST) return write_header(0, 1);
    return 0;
}

static int gc(store_t *st)
{
    uint32_t other = (st->d == D_ERASE_FIRST) ? 0u : 1u - st->active;
    uint32_t slot = 1;
    int k;
    if (st->d == D_ERASE_FIRST) {
        if (erase_sector(0) != 0) return -1;                       /* everything is gone from here ... */
        for (k = 0; k < NKEYS; k++)
            if (st->live[k] >= 0) { if (write_record(0, slot++, (uint32_t)k, (uint32_t)st->live[k]) != 0) return -1; }
        st->next = slot;
        return 0;
    }
    st->epoch++;
    if (erase_sector(other) != 0) return -1;
    if (st->d == D_HEADER_FIRST && write_header(other, st->epoch) != 0) return -1;
    for (k = 0; k < NKEYS; k++)
        if (st->live[k] >= 0) { if (write_record(other, slot++, (uint32_t)k, (uint32_t)st->live[k]) != 0) return -1; }
    if (st->d == D_COMMIT_LAST && write_header(other, st->epoch) != 0) return -1;
    st->active = other;
    st->next = slot;
    return 0;
}

static int put(store_t *st, uint32_t key, uint32_t val)
{
    if (st->next >= SLOTS && gc(st) != 0) return -1;
    if (write_record(st->active, st->next, key, val) != 0) return -1;
    st->live[key] = (int32_t)val;
    st->next++;
    return 0;
}

static int check(const store_t *got, const int32_t *acked, int infl_key, int32_t infl_val, const char **why)
{
    int k;
    for (k = 0; k < NKEYS; k++) {
        int ok_infl = (k == infl_key && got->live[k] == infl_val);
        if (acked[k] >= 0) {
            if (got->live[k] < 0) { *why = "an acknowledged key is missing after recovery"; return RES_LOST; }
            if (got->live[k] != acked[k] && !ok_infl) { *why = "a key has a stale or wrong value after recovery"; return RES_CORRUPT; }
        } else if (got->live[k] >= 0 && !ok_infl) {
            *why = "a key that was never written has a value"; return RES_CORRUPT;
        }
    }
    return RES_OK;
}

static int dev_none(int cmd) { return devctl(fd, cmd, NULL, 0, NULL); }

static int run_once(int d, uint32_t cut, uint32_t seed, fail_t *f, uint32_t *kind_out)
{
    store_t st, rec;
    ff_powercut_t pc;
    ff_stats_t stt;
    int32_t acked[NKEYS];
    uint32_t i;
    int k, res, phase = 1, infl_key = -1;
    int32_t infl_val = -1;
    const char *why = "";

    for (k = 0; k < NKEYS; k++) acked[k] = -1;
    dev_none(FF_DCMD_RESET_ALL);
    format_store(d, &st);
    if (cut) {
        pc.after_ops = cut - 1u; pc.seed = seed;
        devctl(fd, FF_DCMD_POWER_CUT, &pc, sizeof(pc), NULL);
    }
    for (i = 0; i < NPUT; i++) {
        uint32_t key = i % NKEYS, val = 1000u + i * 7u;
        infl_key = (int)key; infl_val = (int32_t)val;
        if (put(&st, key, val) != 0) break;
        acked[key] = (int32_t)val;
        infl_key = -1; infl_val = -1;
    }
    memset(&stt, 0, sizeof(stt));
    devctl(fd, FF_DCMD_STATS, &stt, sizeof(stt), NULL);
    *kind_out = cut ? stt.last_op_kind : 0u;
    dev_none(FF_DCMD_POWER_RESTORE);

    if (recover(d, &rec) != 0) { why = "could not read the flash after recovery"; res = RES_LOST; goto done; }
    res = check(&rec, acked, infl_key, infl_val, &why);
    if (res != RES_OK) goto done;

    phase = 2;
    st = rec;
    for (k = 0; k < NKEYS; k++) acked[k] = rec.live[k];
    for (i = 0; i < NPOST; i++) {
        uint32_t key = i % NKEYS, val = 5000u + i * 11u;
        if (put(&st, key, val) != 0) { why = "a write failed after recovery"; res = RES_LOST; goto done; }
        acked[key] = (int32_t)val;
    }
    if (recover(d, &rec) != 0) { why = "could not read the flash after the second restart"; res = RES_LOST; goto done; }
    res = check(&rec, acked, -1, -1, &why);

done:
    if (res != RES_OK && !f->have) {
        f->have = 1; f->cls = res; f->phase = phase; f->cut = cut; f->seed = seed; f->why = why;
        f->torn_kind = stt.last_op_kind; f->torn_off = stt.last_op_offset;
    }
    return res;
}

int main(void)
{
    static fail_t fails[NDESIGN];
    uint32_t tot[NDESIGN][4];
    int d;
    uint32_t cut, seed;

    fd = open(FF_DEV_PATH, O_RDWR);
    if (fd < 0) { printf("FFGCRESULT|FAIL\n"); return 2; }
    printf("FFGCCFG|%u|%u|%u|%u\n", NPUT, NPOST, SEEDS, CUTMAX);
    for (d = 0; d < NDESIGN; d++) {
        memset(&fails[d], 0, sizeof(fails[d]));
        memset(tot[d], 0, sizeof(tot[d]));
        printf("FFGCDESIGN|%c|%s\n", DNAME[d], DTEXT[d]);
    }
    for (d = 0; d < NDESIGN; d++) {
        for (cut = 0; cut <= CUTMAX; cut++) {
            char row[SEEDS + 1];
            uint32_t runs = cut ? SEEDS : 1u, kind = 0, k1 = 0, ok = 0, lost = 0, cor = 0;
            for (seed = 1; seed <= runs; seed++) {
                int res = run_once(d, cut, seed, &fails[d], &kind);
                if (seed == 1) k1 = kind;
                row[seed - 1] = (char)('0' + res);
                if (res == RES_OK) ok++; else if (res == RES_LOST) lost++; else cor++;
            }
            row[runs] = '\0';
            printf("FFGCROW|%c|%u|%s|%u\n", DNAME[d], cut, row, k1);
            tot[d][0] += runs; tot[d][1] += ok; tot[d][2] += lost; tot[d][3] += cor;
        }
        printf("FFGCSUM|%c|%u|%u|%u|%u\n", DNAME[d], tot[d][0], tot[d][1], tot[d][2], tot[d][3]);
        if (fails[d].have) {
            fail_t *f = &fails[d];
            printf("FFGCFAIL|%c|%u|%u|%s|%d|%u|%u|%s\n", DNAME[d], f->cut, f->seed,
                   f->cls == RES_LOST ? "LOST_ACKED" : "CORRUPT_ACCEPTED", f->phase, f->torn_kind, f->torn_off, f->why);
        }
    }
    dev_none(FF_DCMD_RESET_ALL);
    close(fd);
    printf("FFGCRESULT|%s\n", (tot[2][2] + tot[2][3] == 0 && tot[0][2] + tot[0][3] > 0 && tot[1][2] + tot[1][3] > 0) ? "PASS" : "FAIL");
    return 0;
}
