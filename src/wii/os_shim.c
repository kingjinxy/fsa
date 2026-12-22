#include <malloc.h>
#include <stdlib.h>
#include <ogc/system.h>
#include <wii/os_shim.h>

static OSThread mainThread;
#define THREAD_MAGIC 0x54485244u /* "THRD" */

/* OS priority 0..31 -> kernel 0..0x7c; the kernel's main thread is 0x3f. */
#define KPRIO(p) ((p) * 4)

OSThread *OSGetCurrentThread(void) {
    KThread *k = KThreadGetSelf();
    if (k->user) return (OSThread *)k->user;
    mainThread.kt = k;
    return &mainThread;
}

static sptr threadMain(void *arg) {
    OSThread *t = arg;
    OSExitThread(t->func(t->param));
    return 0;
}

/* The OS creates a thread suspended; OSResumeThread starts it. */
BOOL OSCreateThread(OSThread *t, OSThreadStartFunction func, void *param, void *stack, u32 stackSize, OSPriority prio, u16 attr) {
    t->stackBase = stack; /* the kernel only needs the top */
    t->stackEnd = (u8 *)stack - stackSize;
    t->cancelled = FALSE;
    t->func = func;
    t->param = param;
    t->prio = prio;
    t->attr = attr;
    t->qnext = 0;
    if (t->magic != THREAD_MAGIC || !t->kt) { /* a record reused after its thread ended keeps its kernel thread */
        t->kt = memalign(32, sizeof(KThread));
        if (!t->kt) return FALSE;
        t->magic = THREAD_MAGIC;
    }
    KThreadPrepare(t->kt, threadMain, t, stack, KPRIO(prio));
    t->kt->user = t;
    t->kt->suspend = 1;
    return TRUE;
}

s32 OSResumeThread(OSThread *t) {
    u32 lvl = IRQ_Disable();
    s32 old = t->kt->suspend;
    if (old > 0) KThreadResume(t->kt); /* it takes one off the count itself */
    IRQ_Restore(lvl);
    return old;
}

s32 OSSuspendThread(OSThread *t) {
    u32 lvl = IRQ_Disable();
    s32 old = t->kt->suspend;
    KThreadSuspend(t->kt);
    IRQ_Restore(lvl);
    return old;
}

void OSYieldThread(void) { KThreadYield(); }
void OSExitThread(void *val) { KThreadExit((sptr)val); }
BOOL OSJoinThread(OSThread *t, void **val) {
    sptr rc = KThreadJoin(t->kt);
    if (val) *val = (void *)rc;
    return TRUE;
}
BOOL OSIsThreadTerminated(OSThread *t) { return t->cancelled || t->kt->state == KTHR_STATE_FINISHED; }

void OSDetachThread(OSThread *t) { t->attr |= OS_THREAD_ATTR_DETACH; }

/* The kernel cannot kill a thread. A suspended thread is never made runnable
   again, even if the queue it waits on is signalled, so suspending it for good
   stops it the same way. Unlike the OS this does not release mutexes it holds
   and leaves the thread on its wait queue. */
void OSCancelThread(OSThread *t) {
    if (t == OSGetCurrentThread()) OSExitThread(0);
    t->cancelled = TRUE;
    OSSuspendThread(t);
}
OSPriority OSGetThreadPriority(OSThread *t) { return t->prio; }

void OSInitThreadQueue(OSThreadQueue *q) { q->head = 0; }

void OSSleepThread(OSThreadQueue *q) {
    OSThread *self = OSGetCurrentThread();
    u32 lvl = IRQ_Disable();
    OSThread **p = &q->head;
    while (*p) p = &(*p)->qnext;
    *p = self;
    self->qnext = 0;
    KThreadSuspend(self->kt);
    IRQ_Restore(lvl);
}

void OSWakeupThread(OSThreadQueue *q) {
    u32 lvl = IRQ_Disable();
    OSThread *t = q->head;
    q->head = 0;
    while (t) {
        OSThread *next = t->qnext;
        t->qnext = 0;
        KThreadResume(t->kt);
        t = next;
    }
    IRQ_Restore(lvl);
}

void OSInitMutex(OSMutex *m) { m->m.mutex.owner = 0; m->m.counter = 0; }
void OSLockMutex(OSMutex *m) { KRMutexLock(&m->m); }
void OSUnlockMutex(OSMutex *m) { KRMutexUnlock(&m->m); }
BOOL OSTryLockMutex(OSMutex *m) { return KRMutexTryLock(&m->m); }

void OSInitCond(OSCond *c) { c->cv.dummy = 0; }
void OSSignalCond(OSCond *c) { KCondVarBroadcast(&c->cv); }

/* The OS mutex is recursive: release every level, wait, take them back. */
void OSWaitCond(OSCond *c, OSMutex *m) {
    u32 n = m->m.counter;
    m->m.counter = 1;
    KCondVarWait(&c->cv, &m->m.mutex);
    m->m.counter = n;
}

void OSInitMessageQueue(OSMessageQueue *q, OSMessage *array, s32 count) {
    q->lock.owner = 0;
    q->notEmpty.dummy = q->notFull.dummy = 0;
    q->msgArray = array;
    q->msgCount = count;
    q->firstIndex = q->usedCount = 0;
}

static BOOL put(OSMessageQueue *q, OSMessage msg, s32 flags, BOOL front) {
    KMutexLock(&q->lock);
    while (q->usedCount == q->msgCount) {
        if (flags != OS_MESSAGE_BLOCK) { KMutexUnlock(&q->lock); return FALSE; }
        KCondVarWait(&q->notFull, &q->lock);
    }
    if (front) {
        q->firstIndex = (q->firstIndex + q->msgCount - 1) % q->msgCount;
        q->msgArray[q->firstIndex] = msg;
    } else {
        q->msgArray[(q->firstIndex + q->usedCount) % q->msgCount] = msg;
    }
    q->usedCount++;
    KCondVarBroadcast(&q->notEmpty);
    KMutexUnlock(&q->lock);
    return TRUE;
}

BOOL OSSendMessage(OSMessageQueue *q, OSMessage msg, s32 flags) { return put(q, msg, flags, FALSE); }
BOOL OSJamMessage(OSMessageQueue *q, OSMessage msg, s32 flags) { return put(q, msg, flags, TRUE); }

BOOL OSReceiveMessage(OSMessageQueue *q, OSMessage *msg, s32 flags) {
    KMutexLock(&q->lock);
    while (q->usedCount == 0) {
        if (flags != OS_MESSAGE_BLOCK) { KMutexUnlock(&q->lock); return FALSE; }
        KCondVarWait(&q->notEmpty, &q->lock);
    }
    if (msg) *msg = q->msgArray[q->firstIndex];
    q->firstIndex = (q->firstIndex + 1) % q->msgCount;
    q->usedCount--;
    KCondVarBroadcast(&q->notFull);
    KMutexUnlock(&q->lock);
    return TRUE;
}

/* IRQ_Disable returns the MSR[EE] bit (0x8000), not 0/1. */
BOOL OSDisableInterrupts(void) { return IRQ_Disable() & MSR_EE ? TRUE : FALSE; }
BOOL OSEnableInterrupts(void) { u32 l = IRQ_Disable(); IRQ_Restore(MSR_EE); return l & MSR_EE ? TRUE : FALSE; }
BOOL OSRestoreInterrupts(BOOL level) { u32 l = IRQ_Disable(); IRQ_Restore(level ? MSR_EE : 0); return l & MSR_EE ? TRUE : FALSE; }

void OSTimeInit(void) {
    *(volatile u32 *)0x800000F8 = OS_BUS_CLOCK;
    *(volatile u32 *)0x800000FC = OS_CORE_CLOCK;
}

OSTime OSGetTime(void) { return OSKernelToGameTicks(PPCGetTickCount()); }
OSTick OSGetTick(void) { return (OSTick)OSGetTime(); }

static void alarmFired(KTickTask *t) {
    OSAlarm *a = (OSAlarm *)t;
    a->handler(a, 0);
}

void OSCreateAlarm(OSAlarm *a) {
    a->task.fn = 0; /* not queued */
    a->handler = 0;
    a->tag = 0;
}

void OSSetAlarm(OSAlarm *a, OSTime tick, OSAlarmHandler handler) {
    a->handler = handler;
    KTickTaskStart(&a->task, alarmFired, tick > 0 ? OSGameToKernelTicks(tick) : 0, 0);
}

void OSSetAbsAlarm(OSAlarm *a, OSTime time, OSAlarmHandler handler) {
    OSSetAlarm(a, time - OSGetTime(), handler);
}

void OSSetPeriodicAlarm(OSAlarm *a, OSTime start, OSTime period, OSAlarmHandler handler) {
    OSTime now = OSGetTime();
    OSTime delay = start - now;
    /* start is absolute; one already past fires at its next period boundary. */
    if (delay < 0 && period > 0) delay = period - (now - start) % period;
    a->handler = handler;
    KTickTaskStart(&a->task, alarmFired, delay > 0 ? OSGameToKernelTicks(delay) : 0, OSGameToKernelTicks(period));
}

void OSCancelAlarm(OSAlarm *a) { KTickTaskStop(&a->task); }

/* The kernel has no scheduler lock: run at its highest priority instead. The caller still
   yields if it blocks, as it would with the scheduler disabled. */
static s32 sched_depth;
static u16 sched_prio;
s32 OSDisableScheduler(void) {
    u32 lvl = IRQ_Disable();
    s32 old = sched_depth++;
    if (old == 0) {
        sched_prio = KThreadGetSelf()->baseprio;
        KThreadSetPrio(KThreadGetSelf(), 0);
    }
    IRQ_Restore(lvl);
    return old;
}
s32 OSEnableScheduler(void) {
    u32 lvl = IRQ_Disable();
    s32 old = sched_depth--;
    if (old == 1) KThreadSetPrio(KThreadGetSelf(), sched_prio);
    IRQ_Restore(lvl);
    return old;
}

/* The game builds its heaps in the whole arena. Taking all of MEM1 from libogc sends its
   malloc on to MEM2. */
static void *arenaLo, *arenaHi;
static void claimArena(void) {
    static int claimed;
    if (claimed) return;
    claimed = 1;
    arenaLo = SYS_GetArena1Lo();
    arenaHi = SYS_GetArena1Hi();
    SYS_SetArena1Lo(arenaHi);
}
void *OSGetArenaLo(void) { claimArena(); return arenaLo; }
void *OSGetArenaHi(void) { claimArena(); return arenaHi; }
void OSSetArenaLo(void *p) { claimArena(); arenaLo = p; }
void OSSetArenaHi(void *p) { claimArena(); arenaHi = p; }

static u8 context[768] __attribute__((aligned(8))); /* room for the SDK's OSContext; stays zero */
OSContext *OSGetCurrentContext(void) { return (OSContext *)context; }
void OSSetCurrentContext(OSContext *c) { (void)c; }
void OSClearContext(OSContext *c) { (void)c; }
void OSFillFPUContext(OSContext *c) { (void)c; }
u32 OSGetStackPointer(void) {
    u32 sp;
    __asm__("mr %0,1" : "=r"(sp));
    return sp;
}
/* Stored, never called: a crash shows libogc's exception screen, not the game's. */
static OSErrorHandler errorHandlers[17];
OSErrorHandler OSSetErrorHandler(u16 error, OSErrorHandler handler) {
    if (error >= 17) return 0;
    OSErrorHandler old = errorHandlers[error];
    errorHandlers[error] = handler;
    return old;
}
/* Stored, never called: only JKRThreadSwitch registers one, and nothing creates it. */
static OSSwitchThreadCallback switchCallback;
OSSwitchThreadCallback OSSetSwitchThreadCallback(OSSwitchThreadCallback cb) {
    OSSwitchThreadCallback old = switchCallback;
    switchCallback = cb;
    return old;
}

/* The one SDK interrupt hook the port needs: the DSP's (dolphin/dsp/dsp.c and the game's handler). */
#define OS_INTERRUPT_DSP_DSP 7
typedef void (*OSInterruptHandler)(s16 interrupt, OSContext *context);
static OSInterruptHandler dspHandler;
static void dspIrq(u32 irq, void *arg) {
    (void)irq;
    (void)arg;
    if (dspHandler) dspHandler(OS_INTERRUPT_DSP_DSP, OSGetCurrentContext());
}
OSInterruptHandler __OSSetInterruptHandler(s16 interrupt, OSInterruptHandler handler) {
    if (interrupt != OS_INTERRUPT_DSP_DSP) abort();
    OSInterruptHandler old = dspHandler;
    dspHandler = handler;
    IRQ_Request(IRQ_DSP_DSP, dspIrq, NULL);
    return old;
}
u32 __OSUnmaskInterrupts(u32 mask) {
    if (mask != 0x80000000u >> OS_INTERRUPT_DSP_DSP) abort();
    __UnmaskIrq(IRQMASK(IRQ_DSP_DSP));
    return 0;
}
void OSRegisterVersion(const char *id) { (void)id; }
