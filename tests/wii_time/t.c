/* The game's clock: GameCube ticks (40.5 MHz) from OSGetTime and the alarms, on the Wii kernel
   (60.75 MHz). Powers off if everything checks out, else hangs. Busy loops: no VIDEO_Init here. */
#include <gccore.h>
#include <unistd.h>
#include "wii/sdk_shim.h"
int probe_game_clock(void);
static void hang(void) { for (;;) {} }
#define NEAR(v, want, pct) ((v) > (want) - (want) / 100 * (pct) && (v) < (want) + (want) / 100 * (pct))
static volatile OSTime fired[3];
static volatile int nfired;
static void h(OSAlarm *a, void *c) { (void)a; (void)c; if (nfired < 3) fired[nfired++] = OSGetTime(); }
int main(void) {
    OSTimeInit();
    if (*(volatile u32 *)0x800000F8 != 162000000u || *(volatile u32 *)0x800000FC != 486000000u) hang();
    /* the game's own headers (OS_TIMER_CLOCK reads __OSBusClock, defined by hw_symbols.ld) agree */
    if (!probe_game_clock()) hang();
    /* kernel <-> game tick conversion is exact on the 3:2 ratio and survives 2000+ years of ticks */
    if (OSKernelToGameTicks(60750000) != 40500000 || OSGameToKernelTicks(40500000) != 60750000) hang();
    s64 big = 60750000LL * 86400 * 365 * 40;
    if (OSKernelToGameTicks(big) != big / 3 * 2 || OSGameToKernelTicks(OSKernelToGameTicks(big)) != big) hang();
    /* a second of usleep is 40.5M game ticks */
    OSTime t0 = OSGetTime();
    usleep(1000000);
    OSTime d = OSGetTime() - t0;
    if (!NEAR(d, 40500000, 5)) hang();
    /* the game's macros and the calendar agree with that clock */
    if (OSTicksToSeconds(d) != 1 && OSTicksToSeconds(d) != 0) hang();
    if (OSMillisecondsToTicks(1) != 40500) hang();
    OSCalendarTime ct;
    OSTicksToCalendarTime(OSSecondsToTicks((OSTime)86400 * 366), &ct); /* 2000 is a leap year */
    if (ct.year != 2001 || ct.month != 0 || ct.day_of_month != 1 || ct.hours != 0) hang();
    /* alarms: one-shot after 1 s of game ticks, periodic every 0.5 s */
    OSAlarm a, b;
    OSCreateAlarm(&a);
    OSCreateAlarm(&b);
    OSTime s = OSGetTime();
    OSSetAlarm(&a, 40500000, h);
    usleep(1500000);
    if (nfired != 1 || !NEAR(fired[0] - s, 40500000, 8)) hang();
    nfired = 0;
    s = OSGetTime();
    OSSetPeriodicAlarm(&b, s + 20250000, 20250000, h);
    usleep(1800000);
    OSCancelAlarm(&b);
    if (nfired < 2 || !NEAR(fired[0] - s, 20250000, 10) || !NEAR(fired[1] - fired[0], 20250000, 10)) hang();
    SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    hang();
}
