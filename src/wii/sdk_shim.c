#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <tuxedo/ppc/cache.h>
#include <ogc/audio.h>
#include <ogc/conf.h>
#include <ogc/consol.h>
#include <ogc/gu.h>
#include <ogc/system.h>
#include <ogc/video.h>
#include "wii/card_shim.h"
#include "wii/sdk_shim.h"

_Static_assert(CARD_TIMER_HZ == OS_TIMER_CLOCK, "card_shim.h assumes the game's (GameCube) timer clock");

void OSPanic(const char *file, s32 line, const char *fmt, ...) {
    va_list ap;
    printf("\nPANIC in %s line %d\n", file, (int)line);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    for (;;) {}
}

/* Dolphin's clock counts from 2000-01-01 00:00:00; time_t from 1970. */
#define OS_EPOCH_2000 946684800LL
void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime *ct) {
    s64 secs = ticks / OS_TIMER_CLOCK, rem = ticks % OS_TIMER_CLOCK;
    if (rem < 0) { rem += OS_TIMER_CLOCK; secs--; }
    time_t t = (time_t)(secs + OS_EPOCH_2000);
    struct tm tm;
    gmtime_r(&t, &tm);
    ct->seconds = tm.tm_sec; ct->minutes = tm.tm_min; ct->hours = tm.tm_hour;
    ct->day_of_month = tm.tm_mday; ct->month = tm.tm_mon; ct->year = tm.tm_year + 1900;
    ct->week_day = tm.tm_wday; ct->year_day = tm.tm_yday;
    ct->milliseconds = (s32)OSTicksToMilliseconds(rem);
    ct->microseconds = (s32)(OSTicksToMicroseconds(rem) % 1000);
}

/* GC keeps this in SRAM across boots; here it starts from the Wii's own setting.
   TODO: persist it with the port's other options. */
static s32 progressive = -1;
u32 OSGetProgressiveMode(void) {
    if (progressive < 0) progressive = SYS_GetProgressiveScan() ? 1 : 0;
    return progressive;
}
void OSSetProgressiveMode(u32 mode) { progressive = mode ? 1 : 0; }

void (*OSRestartHook)(u32 resetCode);
u32 OSBootResetCode;
u32 OSGetResetCode(void) { return OSBootResetCode; }

/* Nothing in the port survives a reset by itself: the launcher's relaunch keeps the
   game's save region (0x80700000) if it restarts the game. */
void OSSetSaveRegion(void *start, void *end) { (void)start; (void)end; }
u32 OSSetBootDol(u32 dolOffset) { (void)dolOffset; return 0; }

/* The game polls this every frame and acts on press followed by release
   (JUTGamePad::checkResetSwitch). On the Wii the IOS reports the press as an event
   (libogc's reset callback) and SYS_ResetButtonDown() reads the PI bit, which only holds
   while the button is down, so a press shorter than a frame would be missed: the event
   leaves a pulse that the next poll reports, the level covers a held button. */
static volatile BOOL rsw_pulse;
static void rsw_event(u32 irq, void *ctx) { (void)irq; (void)ctx; rsw_pulse = TRUE; }

/* The Wii power button has no GameCube counterpart. It is reported to the game as a reset press
   so the game's own shutdown (pads, GX, video) runs, and OSResetSystem then powers off instead of
   restarting. If the game never gets there (it ignores resets in some states, e.g. while saving),
   power off anyway after POWER_GRACE_SECS, as the console itself would on a held button. */
#define POWER_GRACE_SECS 5
#define POWER_MAX_SECS 15 /* ... but not past this, however long a save takes */
#define SAVE_WAIT_SECS 10 /* OSResetSystem's wait for an open save window */

static volatile u32 save_busy;
void OSSaveWindowBegin(void) {
    BOOL e = OSDisableInterrupts();
    save_busy++;
    OSRestoreInterrupts(e);
}
void OSSaveWindowEnd(void) {
    BOOL e = OSDisableInterrupts();
    if (save_busy) save_busy--;
    OSRestoreInterrupts(e);
}
static volatile BOOL power_req;
static volatile OSTime power_time;
static void power_event(void) {
    if (!power_req) { power_time = OSGetTime(); power_req = TRUE; }
    rsw_pulse = TRUE;
}

BOOL OSGetResetButtonState(void) {
    static BOOL hooked;
    if (!hooked) {
        SYS_SetResetCallback(rsw_event);
        SYS_SetPowerCallback(power_event);
        hooked = TRUE;
    }
    if (power_req) {
        OSTime waited = OSGetTime() - power_time;
        if (waited > OSSecondsToTicks((OSTime)POWER_MAX_SECS) ||
            (waited > OSSecondsToTicks((OSTime)POWER_GRACE_SECS) && !save_busy))
            SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    }
    BOOL down = SYS_ResetButtonDown() || rsw_pulse;
    rsw_pulse = FALSE;
    return down;
}
BOOL OSGetResetSwitchState(void) { return OSGetResetButtonState(); }

/* Dolphin's RESTART/HOTRESET are not libogc's SYS_RESTART/SYS_HOTRESET (libogc's HOTRESET
   restarts the application): the game's hot resets all mean "leave to the menu" (disc
   removed, "quit" on the save and file screens). */
void OSResetSystem(s32 reset, u32 resetCode, s32 forceMenu) {
    (void)forceMenu;
    /* like the SDK's card shutdown hook: let a save in progress finish */
    OSTime t0 = OSGetTime();
    while (save_busy && OSGetTime() - t0 < OSSecondsToTicks((OSTime)SAVE_WAIT_SECS))
        usleep(1000);
    AUDIO_StopDMA();
    if (power_req) { /* the power button asked for this reset */
        SYS_ResetSystem(SYS_POWEROFF, 0, 0);
        return;
    }
    switch (reset) {
    case OS_RESET_SHUTDOWN:
        SYS_ResetSystem(SYS_SHUTDOWN, 0, 0);
        return;
    case OS_RESET_RESTART:
        if (OSRestartHook) OSRestartHook(resetCode);
        /* fall through */
    default:
        SYS_ResetSystem(SYS_RETURNTOMENU, 0, 0);
    }
}

void DCFlushRange(void *start, u32 len) { PPCDCacheFlush(start, len); }
void DCStoreRange(void *start, u32 len) { PPCDCacheStore(start, len); }

u32 VIGetDTVStatus(void) { return VIDEO_HaveComponentCable() ? 1 : 0; }
void VIWaitForRetrace(void) { VIDEO_WaitVSync(); }

/* PSVECMag, PSVECDistance and C_VECReflect are in mtx_ps.c. */

/* libogc has these only as macros or inlines (the latter need asm labels to become symbols). */
#undef DCInvalidateRange
#undef DCStoreRangeNoSync
#undef DCZeroRange
void DCInvalidateRange(void *p, u32 n) { PPCDCacheInvalidate(p, n); }
void DCStoreRangeNoSync(void *p, u32 n) {
    for (u32 a = (u32)p & ~31u; a < (u32)p + n; a += 32) __asm__ volatile("dcbst 0,%0" :: "r"(a) : "memory");
}
void DCZeroRange(void *p, u32 n) { PPCDCacheZero(p, n); }
void sym_PPCSync(void) __asm__("PPCSync");
u32 sym_PPCMfmsr(void) __asm__("PPCMfmsr");
void sym_PPCMtmsr(u32 v) __asm__("PPCMtmsr");
u32 sym_PPCMfhid2(void) __asm__("PPCMfhid2");
/* The SDK's PPCSync is an `sc` into its own exception handler, which ends in `sync`. */
void sym_PPCSync(void) { __asm__ volatile("sync" ::: "memory"); }
u32 sym_PPCMfmsr(void) { u32 v; __asm__ volatile("mfmsr %0" : "=r"(v)); return v; }
void sym_PPCMtmsr(u32 v) { __asm__ volatile("mtmsr %0" :: "r"(v)); }
u32 sym_PPCMfhid2(void) { u32 v; __asm__ volatile("mfspr %0,920" : "=r"(v)); return v; }

/* libogc counts retraces but does not export the count: count in the pre-retrace callback. */
static volatile u32 retraces;
static VIRetraceCallback pre_cb;
static int pre_hooked;
static void on_pre_retrace(u32 n) {
    retraces++;
    if (pre_cb) pre_cb(n);
}
static void hook_pre_retrace(void) {
    if (!pre_hooked) {
        pre_hooked = 1;
        VIDEO_SetPreRetraceCallback(on_pre_retrace);
    }
}
VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback cb) {
    VIRetraceCallback old = pre_cb;
    pre_cb = cb;
    hook_pre_retrace();
    return old;
}
u32 VIGetRetraceCount(void) {
    hook_pre_retrace();
    return retraces;
}

/* The game only asks for mode 3, which is what libogc's PAD always uses. */
void PADSetAnalogMode(u32 mode) { (void)mode; }

u32 __OSFpscrEnableBits;
/* MSL's float.h / math.h constants. */
const u32 __float_nan = 0x7FFFFFFF, __float_huge = 0x7F800000, __float_max = 0x7F7FFFFF, __float_epsilon = 0x34000000;

/* libogc's start-up has done everything before main(). */
void OSInit(void) {}

/* MSL's tolower (USA G4SE01 0x8006A36C). The game only declares it, weak, so without this the call goes nowhere. */
int tolower(int c) {
    extern const u8 __lower_map[];
    return c == -1 ? -1 : __lower_map[(u8)c];
}
