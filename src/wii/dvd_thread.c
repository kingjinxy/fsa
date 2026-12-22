/* libogc threading for dvd_shim.c (which is built with the SDK's headers, not libogc's). */
#include <ogc/cache.h>
#include <ogc/mutex.h>
#include <ogc/cond.h> /* needs mutex.h first */
#include <ogc/irq.h>
#include <ogc/lwp.h>
#include "wii/dvd_shim.h"

static mutex_t lock;
static cond_t cond;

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
