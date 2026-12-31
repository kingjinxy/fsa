/* libogc threading for dvd_shim.c (which is built with the SDK's headers, not libogc's). */
#include <ogc/cache.h>
#include <ogc/mutex.h>
#include <ogc/cond.h> /* needs mutex.h first */
#include <ogc/ipc.h>
#include <stdlib.h>
#include <string.h>
#include <ogc/irq.h>
#include <ogc/lwp.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/system.h>
#include "wii/dvd_shim.h"

static mutex_t lock;
static cond_t cond;

static s32 di = -1;
static void *disc_fst;

void dvd_disc_init(void) {
    if (memcmp((const void *)0x80000000, PORT_DISC_ID, 6)) return;
    const void *at = *(void *const *)0x80000038;
    u32 size = *(const u32 *)0x8000003C;
    if ((u32)at < 0x80000000 || size < 12 || size > 0x100000 || !(disc_fst = malloc(size + 1))) return;
    memcpy(disc_fst, at, size);
    ((char *)disc_fst)[size] = 0;
    di = IOS_Open("/dev/di", 0); /* the partition the loader opened stays open */
}
const void *dvd_disc_fst(void) { return di >= 0 ? disc_fst : NULL; }
int dvd_disc_read(void *addr, unsigned long length, unsigned long words) {
    static u32 in[8] __attribute__((aligned(32))); /* one reader thread */
    in[0] = 0x71u << 24;
    in[1] = length;
    in[2] = words;
    return IOS_Ioctl(di, 0x71, in, sizeof in, addr, length) == 1;
}

static void *run(void *thread) {
    ((void (*)(void))thread)();
    return NULL;
}
void dvd_start(void (*thread)(void)) {
    static lwp_t t;
    LWP_MutexInit(&lock, false);
    LWP_CondInit(&cond);
    LWP_CreateThread(&t, run, (void *)thread, NULL, 0x4000, LWP_PRIO_HIGHEST);
}
void dvd_lock(void) { LWP_MutexLock(lock); }
void dvd_unlock(void) { LWP_MutexUnlock(lock); }
void dvd_wait(void) { LWP_CondWait(cond, lock); }
void dvd_broadcast(void) { LWP_CondBroadcast(cond); }
unsigned long dvd_irq_off(void) { return IRQ_Disable(); }
void dvd_irq_restore(unsigned long level) { IRQ_Restore(level); }
void dvd_flush(void *addr, unsigned long length) { DCFlushRange(addr, length); }

void dvd_timed(unsigned long bytes) {
    static u64 start, said;
    static u32 reads, total, us, longest;
    u64 now = gettime();
    if (!bytes) { start = now; return; }
    u32 took = ticks_to_microsecs(now - start);
    reads++, total += bytes, us += took;
    if (took > longest) longest = took;
    if (ticks_to_secs(now - said) < 5) return;
    SYS_Report("dvd: %u reads, %u KB, %u us average, %u us longest\n", reads, total / 1024, us / reads, longest);
    said = now, reads = total = us = longest = 0;
}
