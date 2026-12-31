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
#include <ogc/pad.h>
#include <ogc/system.h>
#include <ogc/video.h>
#include "wii/card_shim.h"
#include "wii/sdk_shim.h"

/* diag.c, dvd_shim.c and main.c; weak so the tests can link this file without them */
void diag_shutdown(void) __attribute__((weak));
void dvd_stop(void) __attribute__((weak));
void ds_stop(void) __attribute__((weak));
void shim_active(void) __attribute__((weak)); /* dim.c */
const void *dvd_disc_fst(void) __attribute__((weak));
int wiimote_home(void) __attribute__((weak));
void wiimote_stop(void) __attribute__((weak));

_Static_assert(CARD_TIMER_HZ == OS_TIMER_CLOCK, "card_shim.h assumes the game's (GameCube) timer clock");

void OSPanic(const char *file, s32 line, const char *fmt, ...) {
    va_list ap;
    printf("\nPANIC in %s line %d\n", file, (int)line);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    __builtin_trap(); /* libogc's crash screen, with the call stack */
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
    /* the Wii's own setting; the game doesn't ask (wii_patch.py) */
    if (progressive < 0) progressive = CONF_GetProgressiveScan() > 0 && VIDEO_HaveComponentCable();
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

/* The Wii power button has no GameCube counterpart, and a reset press only takes the game back to
   its title screen, so it doesn't go through the game: power off once no save is being written,
   and after POWER_MAX_SECS whatever happens. */
#define POWER_MAX_SECS 15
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
/* R + Z + B + D-pad down, or HOME on a Wii Remote, returns to the Homebrew Channel. It does not go through the game: a reset
   press only takes the game back to its title screen. It waits for a save being written. */
enum { STAY, POWER_OFF, TO_LOADER };
static volatile int leaving;
static volatile OSTime leave_time;
static void leave(int where) {
    if (!leaving) leave_time = OSGetTime();
    leaving = where;
}
static void power_event(void) { leave(POWER_OFF); }

/* The one way out, to the Homebrew Channel (libogc: the system menu if there is none). Nothing
   of ours may still be using the hardware or the card when libogc takes them down. */
static void quit(void) {
    /* more than one of the game's threads can get here, and shutting down takes a while */
    static int quitting;
    OSDisableInterrupts();
    int first = !quitting;
    quitting = 1;
    OSEnableInterrupts(); /* the waits below need them */
    while (!first) sleep(1);
    VIDEO_SetPreRetraceCallback(NULL); /* no more game code each frame */
    AUDIO_RegisterDMACallback(NULL);
    AUDIO_StopDMA();
    for (int i = 0; i < 4; i++) PAD_ControlMotor(i, PAD_MOTOR_STOP);

    VIDEO_SetBlack(TRUE);
    VIDEO_Flush();
    VIDEO_WaitVSync(); /* and the motor stops reach the controllers */
    VIDEO_WaitVSync();

    SYS_Report(leaving == POWER_OFF ? "powering off\n" : "leaving the game\n");
    if (wiimote_stop) wiimote_stop();
    if (ds_stop) ds_stop();             /* gives the radio back */
    if (dvd_stop) dvd_stop();           /* it reads the card */
    if (diag_shutdown) diag_shutdown(); /* log, network, card */
    if (leaving == POWER_OFF) SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    /* started from the disc: to the Wii Menu, whatever a Homebrew Channel left in memory */
    if (dvd_disc_fst && dvd_disc_fst()) *(volatile u32 *)0x80001804 = 0;
    _exit(0); /* not exit(): the game's static destructors never run on the GameCube either */
}

#define EXIT_COMBO (PAD_TRIGGER_R | PAD_TRIGGER_Z | PAD_BUTTON_B | PAD_BUTTON_DOWN)
static void leave_if_ready(void) {
    if (leaving && !save_busy) quit();
}
void shim_watch(void) { /* diag.c, once a second: the game may have stopped polling */
    if (leaving == POWER_OFF && OSGetTime() - leave_time > OSSecondsToTicks((OSTime)POWER_MAX_SECS))
        SYS_ResetSystem(SYS_POWEROFF, 0, 0);
}
static int in_use(const PADStatus *s) { /* for dim.c: anything pressed or pushed */
    return s->button || abs(s->stickX) > 24 || abs(s->stickY) > 24 || abs(s->substickX) > 24 ||
           abs(s->substickY) > 24 || s->triggerL > 40 || s->triggerR > 40;
}
void shim_pad(const PADStatus *status) { /* diag.c, after each PADRead */
    for (int i = 0; i < 4; i++)
        if (shim_active && status[i].err == 0 && in_use(&status[i])) shim_active();
    for (int i = 0; i < 4; i++)
        if (!leaving && status[i].err == 0 && (status[i].button & EXIT_COMBO) == EXIT_COMBO) leave(TO_LOADER);
    if (!leaving && wiimote_home && wiimote_home()) leave(TO_LOADER);
    leave_if_ready();
}

BOOL OSGetResetButtonState(void) {
    static BOOL hooked;
    if (!hooked) {
        SYS_SetResetCallback(rsw_event);
        SYS_SetPowerCallback(power_event);
        hooked = TRUE;
    }
    leave_if_ready();
    BOOL down = SYS_ResetButtonDown() || rsw_pulse;
    rsw_pulse = FALSE;
    return down;
}
BOOL OSGetResetSwitchState(void) { return OSGetResetButtonState(); }

/* Dolphin's RESTART/HOTRESET are not libogc's SYS_RESTART/SYS_HOTRESET (libogc's HOTRESET
   restarts the application): the game's hot resets all mean "leave to the menu" (disc
   removed, "quit" on the save and file screens), which here is quit(). */
void OSResetSystem(s32 reset, u32 resetCode, s32 forceMenu) {
    (void)forceMenu;
    /* like the SDK's card shutdown hook: let a save in progress finish */
    OSTime t0 = OSGetTime();
    while (save_busy && OSGetTime() - t0 < OSSecondsToTicks((OSTime)SAVE_WAIT_SECS))
        usleep(1000);
    AUDIO_StopDMA();
    if (leaving) { /* the power button or the exit buttons asked for this reset */
        quit();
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
        quit();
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

/* libogc 3's LCStoreBlocks strips the top bits from the locked-cache address instead of the memory
   one, so the copy reads address 0: a DSI on a console (Dolphin lets it pass). This is the SDK's. */
void __wrap_LCStoreBlocks(void *dest, void *tag, u32 blocks) {
    u32 upper = ((blocks >> 2) & 0x1F) | ((u32)dest & 0x0FFFFFFF);
    u32 lower = ((blocks << 2) & 0xC) | (u32)tag | 0x2;
    __asm__ volatile("mtspr 922,%0\n\tmtspr 923,%1" : : "r"(upper), "r"(lower));
}
/* libogc 3's LCQueueWait looks at the wrong bits of HID2 and never waits: the movie decoder then overwrote the left of a
   strip still being copied out. The queue's length is in bits 4-7, as in the SDK's. */
void __wrap_LCQueueWait(u32 length) {
    u32 hid2;
    do __asm__ volatile("mfspr %0,920" : "=r"(hid2));
    while ((hid2 >> 24 & 0xF) > length);
}
