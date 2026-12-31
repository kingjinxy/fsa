/* Dolphin OS threads, mutexes, conds, message queues and interrupt control
   over libogc's tuxedo kernel. Names and semantics follow the Dolphin SDK
   (libs/sdk/include/dolphin/os); see docs/WII_OS_SHIM.md. */
#pragma once
#include <ogc/irq.h>
#include <tuxedo/sync.h>
#include <tuxedo/thread.h>
#include <gctypes.h>
#include <gcbool.h>

typedef s32 OSPriority; /* 0 highest, 31 lowest */
typedef struct OSThread OSThread;
typedef struct OSThreadQueue { OSThread *head; } OSThreadQueue;
typedef void *(*OSThreadStartFunction)(void *);

/* The game allocates OSThread itself, with the SDK's size, and JKRThread reads stackBase and
   stackEnd: so this has the SDK's size and places, keeps its own fields where the SDK keeps the
   register context, and holds the kernel's much larger thread record by pointer. */
struct OSThread {
    union {
        u8 context[0x2C8];
        struct {
            u32 magic; /* kt is ours and can be reused */
            KThread *kt;
            OSThread *qnext;
            OSThreadStartFunction func;
            void *param;
            BOOL cancelled;
            OSThreadQueue *queue; /* it sleeps on */
        };
    };
    u16 state, attr;
    s32 suspend;
    OSPriority prio, base;
    u8 sdk1[0x304 - 0x2D8];
    u8 *stackBase, *stackEnd; /* as the SDK: base is the top */
    u8 sdk2[0x318 - 0x30C];
};
_Static_assert(sizeof(struct OSThread) == 0x318 && __builtin_offsetof(struct OSThread, stackBase) == 0x304, "SDK OSThread layout");
#define OS_THREAD_ATTR_DETACH 0x0001u

typedef struct OSMutex { KRMutex m; } OSMutex;
typedef struct OSCond { KCondVar cv; } OSCond;

_Static_assert(sizeof(OSMutex) <= 0x18 && sizeof(OSCond) <= 8 && sizeof(OSThreadQueue) <= 8, "SDK sizes");
typedef void *OSMessage;
typedef struct OSMessageQueue {
    OSMessage *msgArray;
    s32 msgCount, firstIndex, usedCount;
} OSMessageQueue;
_Static_assert(sizeof(OSMessageQueue) <= 0x20, "SDK size");
#define OS_MESSAGE_NOBLOCK 0
#define OS_MESSAGE_BLOCK 1

BOOL OSCreateThread(OSThread *t, OSThreadStartFunction func, void *param, void *stack, u32 stackSize, OSPriority prio, u16 attr);
s32 OSResumeThread(OSThread *t);
s32 OSSuspendThread(OSThread *t);
OSThread *OSGetCurrentThread(void);
void OSYieldThread(void);
void OSExitThread(void *val);
void OSCancelThread(OSThread *t);
void OSDetachThread(OSThread *t);
BOOL OSJoinThread(OSThread *t, void **val);
BOOL OSIsThreadTerminated(OSThread *t);
OSPriority OSGetThreadPriority(OSThread *t);
void OSInitThreadQueue(OSThreadQueue *q);
void OSSleepThread(OSThreadQueue *q);
void OSWakeupThread(OSThreadQueue *q);

void OSInitMutex(OSMutex *m);
void OSLockMutex(OSMutex *m);
void OSUnlockMutex(OSMutex *m);
BOOL OSTryLockMutex(OSMutex *m);
void OSInitCond(OSCond *c);
void OSWaitCond(OSCond *c, OSMutex *m);
void OSSignalCond(OSCond *c);

void OSInitMessageQueue(OSMessageQueue *q, OSMessage *array, s32 count);
BOOL OSSendMessage(OSMessageQueue *q, OSMessage msg, s32 flags);
BOOL OSJamMessage(OSMessageQueue *q, OSMessage msg, s32 flags);
BOOL OSReceiveMessage(OSMessageQueue *q, OSMessage *msg, s32 flags);

BOOL OSDisableInterrupts(void);
BOOL OSEnableInterrupts(void);
BOOL OSRestoreInterrupts(BOOL level);

/* Time: the game sees the GameCube's clocks on every console (bus 162 MHz, core 486 MHz,
   timebase 40.5 MHz). Dolphin's os.h reads the bus clock from low memory (0x800000F8); here
   they are fixed. The kernel's timebase is libogc's PPC_TIMER_CLOCK (60.75 MHz on the Wii,
   the same on a GameCube build), so OSGetTime and the alarms convert: a save stamp, a calendar
   conversion or a tick literal in the game then means what it meant on the GameCube
   (docs/WII_SAVE_COMPAT.md). */
#include <tuxedo/ppc/clock.h>
typedef s64 OSTime;
typedef u32 OSTick;
#define OS_BUS_CLOCK 162000000u
#define OS_CORE_CLOCK 486000000u
#define OS_TIMER_CLOCK 40500000u
/* kernel ticks <-> game ticks, split so the 64-bit product can't overflow */
static inline OSTime OSKernelToGameTicks(s64 k) { return k / PPC_TIMER_CLOCK * OS_TIMER_CLOCK + k % PPC_TIMER_CLOCK * OS_TIMER_CLOCK / PPC_TIMER_CLOCK; }
static inline s64 OSGameToKernelTicks(OSTime g) { return g / OS_TIMER_CLOCK * PPC_TIMER_CLOCK + g % OS_TIMER_CLOCK * PPC_TIMER_CLOCK / OS_TIMER_CLOCK; }
#define OSTicksToCycles(ticks) (((ticks) * ((OS_CORE_CLOCK * 2) / OS_TIMER_CLOCK)) / 2)
#define OSTicksToSeconds(ticks) ((ticks) / OS_TIMER_CLOCK)
#define OSTicksToMilliseconds(ticks) ((ticks) / (OS_TIMER_CLOCK / 1000))
#define OSTicksToMicroseconds(ticks) (((ticks)*8) / (OS_TIMER_CLOCK / 125000))
#define OSTicksToNanoseconds(ticks) (((ticks)*8000) / (OS_TIMER_CLOCK / 125000))
#define OSSecondsToTicks(sec) ((sec)*OS_TIMER_CLOCK)
#define OSMillisecondsToTicks(msec) ((msec) * (OS_TIMER_CLOCK / 1000))
#define OSMicrosecondsToTicks(usec) (((usec) * (OS_TIMER_CLOCK / 125000)) / 8)
#define OSNanosecondsToTicks(nsec) (((nsec) * (OS_TIMER_CLOCK / 125000)) / 8000)
/* Call first in main(): the game's own headers read the clocks from low memory, where the real
   OS keeps them (0x800000F8 bus, 0x800000FC core). */
void OSTimeInit(void);
OSTime OSGetTime(void);

/* Alarms on the kernel's tick tasks. The game subclasses OSAlarm (JFWAlarm,
   GbaAlarm), so it stays a plain struct with the task first. The handler gets
   a NULL context: the callers here ignore it. */
#include <tuxedo/tick.h>
typedef struct OSAlarm OSAlarm;
typedef void (*OSAlarmHandler)(OSAlarm *alarm, void *context);
struct OSAlarm {
    KTickTask task; /* first, so a KTickTask* is an OSAlarm* */
    OSAlarmHandler handler;
    u32 tag;
};
_Static_assert(sizeof(OSAlarm) <= 0x28, "SDK size");
void OSCreateAlarm(OSAlarm *a);
void OSSetAlarm(OSAlarm *a, OSTime tick, OSAlarmHandler handler);
void OSSetAbsAlarm(OSAlarm *a, OSTime time, OSAlarmHandler handler);
void OSSetPeriodicAlarm(OSAlarm *a, OSTime start, OSTime period, OSAlarmHandler handler);
void OSCancelAlarm(OSAlarm *a);
OSTick OSGetTick(void);

/* Scheduler lock: no other thread preempts the caller until the matching enable. Calls nest;
   both return the previous depth. */
s32 OSDisableScheduler(void);
s32 OSEnableScheduler(void);
/* The game's MEM1 arena: everything libogc had left of it on the first call. */
void *OSGetArenaLo(void);
void *OSGetArenaHi(void);
void OSSetArenaLo(void *p);
void OSSetArenaHi(void *p);

/* Exception contexts and handlers. libogc handles exceptions and FPU state itself, so these only
   keep what the callers store (JUTException's crash screen, JAudio's DSP interrupt). */
typedef struct OSContext OSContext;
OSContext *OSGetCurrentContext(void);
void OSSetCurrentContext(OSContext *c);
void OSClearContext(OSContext *c);
void OSFillFPUContext(OSContext *c);
u32 OSGetStackPointer(void);
typedef void (*OSErrorHandler)(u16 error, OSContext *context, ...);
OSErrorHandler OSSetErrorHandler(u16 error, OSErrorHandler handler);
typedef void (*OSSwitchThreadCallback)(OSThread *from, OSThread *to);
OSSwitchThreadCallback OSSetSwitchThreadCallback(OSSwitchThreadCallback cb);
