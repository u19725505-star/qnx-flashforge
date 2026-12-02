/* ff_inversion_demo - priority inversion, with and without priority inheritance.
 * Three threads share one CPU:
 *   low    (priority 10)  starts a 45 ms erase and holds the chip for the whole time
 *   medium (priority 25)  burns CPU for 300 ms
 *   high   (priority 40)  tries to read the flash while the erase is running
 * Without priority inheritance the medium thread starves the low thread, so the high thread waits
 * for the medium thread's whole 300 ms. With priority inheritance the low thread is boosted to
 * priority 40 while the high thread waits on it, finishes the erase, and the read completes. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sched.h>
#include <devctl.h>
#include "ff_ioctl.h"

#define TRIALS      5
#define ERASE_US    45000
#define HOG_MS      300
#define PRIO_LOW    10
#define PRIO_MED    25
#define PRIO_HIGH   40

static int prio_ok = 1;
static volatile double hog_end_us;

static double now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3; }

static void set_prio(int prio)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = prio;
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) != 0) prio_ok = 0;
}

static void *low_eraser(void *arg)
{
    int fd = open(FF_DEV_PATH, O_RDWR);
    ff_erase_t e;
    (void)arg;
    set_prio(PRIO_LOW);
    e.sector = 10;
    devctl(fd, FF_DCMD_ERASE, &e, sizeof(e), NULL);
    close(fd);
    return NULL;
}

static void *medium_hog(void *arg)
{
    volatile unsigned long spin = 0;
    (void)arg;
    set_prio(PRIO_MED);
    while (now_us() < hog_end_us) spin++;
    return NULL;
}

static int cmp_dbl(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

static double run_mode(const char *name, int inherit)
{
    ff_lockmode_t lm;
    ff_timing_t t;
    double lat[TRIALS], med;
    uint8_t buf[64];
    int ctl = open(FF_DEV_PATH, O_RDWR), rd = open(FF_DEV_PATH, O_RDWR), i;

    lm.inherit = (uint32_t)inherit; lm.reserved = 0;
    devctl(ctl, FF_DCMD_LOCKMODE, &lm, sizeof(lm), NULL);
    t.mode = FF_TIMING_BLOCKING; t.erase_us = ERASE_US; t.slice_us = 2000; t.reserved = 0;
    devctl(ctl, FF_DCMD_TIMING, &t, sizeof(t), NULL);

    for (i = 0; i < TRIALS; i++) {
        pthread_t th_low, th_med;
        double t_read;
        hog_end_us = now_us() + 10000.0 + HOG_MS * 1000.0;
        pthread_create(&th_low, NULL, low_eraser, NULL);
        usleep(5000);                                   /* the erase is now running and holds the chip */
        pthread_create(&th_med, NULL, medium_hog, NULL);
        usleep(5000);
        t_read = now_us();
        lseek(rd, 0, SEEK_SET);
        read(rd, buf, sizeof(buf));                     /* the high-priority read */
        lat[i] = now_us() - t_read;
        pthread_join(th_low, NULL);
        pthread_join(th_med, NULL);
        printf("FFINVTRIAL|%s|%d|%.0f\n", name, i + 1, lat[i]);
        usleep(50000);
    }
    {
        double s[TRIALS];
        memcpy(s, lat, sizeof(s));
        qsort(s, TRIALS, sizeof(double), cmp_dbl);
        med = s[TRIALS / 2];
        printf("FFINVSUM|%s|%.0f|%.0f|%.0f\n", name, s[0], med, s[TRIALS - 1]);
    }
    t.mode = FF_TIMING_INSTANT;
    devctl(ctl, FF_DCMD_TIMING, &t, sizeof(t), NULL);
    lm.inherit = 1;
    devctl(ctl, FF_DCMD_LOCKMODE, &lm, sizeof(lm), NULL);
    close(ctl);
    close(rd);
    return med;
}

int main(void)
{
    double med_none, med_inherit;
    set_prio(PRIO_HIGH);
    printf("FFINVCFG|%d|%d|%d|%d|%ld\n", ERASE_US, HOG_MS, TRIALS, prio_ok, sysconf(_SC_NPROCESSORS_ONLN));
    med_none = run_mode("none", 0);
    med_inherit = run_mode("inherit", 1);
    printf("FFINVRESULT|%s\n", med_none > 3.0 * med_inherit ? "PASS" : "FAIL");
    return 0;
}
