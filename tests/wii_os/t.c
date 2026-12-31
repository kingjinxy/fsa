// The arena claim, the scheduler lock and the thread calls, in Dolphin.
#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <wii/os_shim.h>

static volatile int ran;
static void *thread(void *p) { (void)p; ran = 1; return 0; }
static u8 stack[0x4000] __attribute__((aligned(32)));
static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad++; } } while (0)

static OSMessageQueue mq;
static OSMessage slot[2], got[4];
static OSThreadQueue tq;
static OSMutex mtx;
static OSCond cond;
static volatile int step, ready;
static void *worker(void *p) {
	for (int i = 0; i < 4; i++) OSReceiveMessage(&mq, &got[i], OS_MESSAGE_BLOCK);
	step = 1;
	OSSleepThread(&tq);
	step = 2;
	OSLockMutex(&mtx);
	OSLockMutex(&mtx); // recursive, and the wait releases both levels
	while (!ready) OSWaitCond(&cond, &mtx);
	OSUnlockMutex(&mtx);
	OSUnlockMutex(&mtx);
	step = 3;
	return p;
}

static OSThreadQueue mainq;
static volatile int woke;
static void *waker(void *p) {
	woke = 1;
	OSWakeupThread(&mainq);
	return p;
}

// A higher-priority worker runs as soon as it can, so each step is visible on return.
static void threads(void) {
	static OSThread t;
	static u8 st[0x4000] __attribute__((aligned(32)));
	OSInitMessageQueue(&mq, slot, 2);
	OSInitThreadQueue(&tq);
	OSInitMutex(&mtx);
	OSInitCond(&cond);
	OSCreateThread(&t, worker, (void *)7, st + sizeof st, sizeof st, 1, 0);
	CHECK(step == 0);
	OSResumeThread(&t);
	for (int i = 1; i <= 4; i++) CHECK(OSSendMessage(&mq, (OSMessage)i, OS_MESSAGE_NOBLOCK));
	CHECK(got[0] == (OSMessage)1 && got[3] == (OSMessage)4 && step == 1);
	OSWakeupThread(&tq);
	CHECK(step == 2);
	OSLockMutex(&mtx); // free: the worker is waiting on the condition
	ready = 1;
	OSSignalCond(&cond);
	CHECK(step == 2);
	OSUnlockMutex(&mtx);
	CHECK(step == 3);
	void *ret;
	CHECK(OSJoinThread(&t, &ret) && ret == (void *)7);
	OSMessage m;
	CHECK(!OSReceiveMessage(&mq, &m, OS_MESSAGE_NOBLOCK));

	// the main thread sleeps too (the SDK's synchronous calls do): a lower-priority thread wakes it
	static OSThread w;
	OSInitThreadQueue(&mainq);
	OSCreateThread(&w, waker, 0, st + sizeof st, sizeof st, 20, 0);
	OSResumeThread(&w);
	CHECK(!woke);
	BOOL level = OSDisableInterrupts();
	while (!woke) OSSleepThread(&mainq);
	OSRestoreInterrupts(level);
	CHECK(woke && OSJoinThread(&w, &ret));
}

// As the game's retrace callback does: an interrupt sends while a thread receives, and a thread above
// both keeps cutting in. A queue that isn't safe from interrupts stops everything here.
static OSMessageQueue iq;
static volatile int sent, busy = 1;
static void tick(OSAlarm *a, void *c) { (void)a, (void)c; sent += OSSendMessage(&iq, (OSMessage)1, OS_MESSAGE_NOBLOCK); }
static u32 some(u32 n) { // 0 to n-1 ticks, so that the three drift through every position
	static u32 r = 1;
	r = r * 1103515245 + 12345;
	return (r >> 16) % n;
}
static void *cutter(void *p) {
	while (busy) {
		KThreadSleepTicks(300 + some(3000));
		PPCBusyWaitTicks(2500);
	}
	return p;
}
static void interrupts(void) {
	static OSMessage room[4];
	static OSThread t;
	static u8 st[0x4000] __attribute__((aligned(32)));
	static OSAlarm alarm;
	int taken = 0;
	OSInitMessageQueue(&iq, room, 4);
	OSCreateThread(&t, cutter, 0, st + sizeof st, sizeof st, 0, 0);
	OSResumeThread(&t);
	OSCreateAlarm(&alarm);
	OSSetPeriodicAlarm(&alarm, OSGetTime(), OSMicrosecondsToTicks(37), tick);
	for (OSMessage m; taken < 100000; taken++) {
		OSReceiveMessage(&iq, &m, OS_MESSAGE_BLOCK);
		PPCBusyWaitTicks(some(1500));
		if (taken % 5000 == 0) printf("interrupts: %d taken\n", taken);
	}
	OSCancelAlarm(&alarm);
	busy = 0;
	CHECK(sent == taken + iq.usedCount);
}

int main(void) {
	SYS_STDIO_Report(true);
	void *lo = OSGetArenaLo(), *hi = OSGetArenaHi();
	CHECK((u32)lo >= 0x80000000 && (u32)hi <= 0x81800000 && (u32)hi - (u32)lo > 0x1000000);
	CHECK(((u32)malloc(0x200000) >> 28) == 9); // libogc's malloc now comes from MEM2
	CHECK(OSGetArenaLo() == lo);

	static OSThread t;
	OSCreateThread(&t, thread, 0, stack + sizeof stack, sizeof stack, 1, 0);
	CHECK(OSDisableScheduler() == 0 && OSDisableScheduler() == 1);
	OSResumeThread(&t); // higher priority than this one: would run at once
	CHECK(!ran);
	CHECK(OSEnableScheduler() == 2 && !ran);
	CHECK(OSEnableScheduler() == 1 && ran);
	void *ret;
	CHECK(OSIsThreadTerminated(&t) && OSJoinThread(&t, &ret) && ret == 0);
	threads();
	interrupts();

	printf("RESULT %d failures, arena %u KiB\n", bad, (unsigned)((u32)hi - (u32)lo) / 1024);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
