/* Dolphin SDK functions libogc has no equivalent for (or whose arguments differ);
   see docs/WII_OS_SHIM.md. */
#pragma once
#include <gctypes.h>
#include <math.h>
#include <ogc/gu.h>
#include "wii/os_shim.h"

typedef struct OSCalendarTime {
    s32 seconds, minutes, hours, day_of_month, month, year, week_day, year_day, milliseconds, microseconds;
} OSCalendarTime;

void DCInvalidateRange(void *p, u32 n);
void DCStoreRangeNoSync(void *p, u32 n);
u32 VIGetRetraceCount(void);
void PADSetAnalogMode(u32 mode);
void OSPanic(const char *file, s32 line, const char *fmt, ...);
void OSTicksToCalendarTime(OSTime ticks, OSCalendarTime *ct);
u32 OSGetProgressiveMode(void);
void OSSetProgressiveMode(u32 mode);
#define OS_RESET_RESTART 0  /* reboot: re-run the boot DOL (or the one OSSetBootDol chose) */
#define OS_RESET_HOTRESET 1 /* hot reset through the IPL: ends in the console menu */
#define OS_RESET_SHUTDOWN 2 /* stop the OS, return to the caller */
/* The save writer brackets every write to the save file (including its fsync) with these. While a
   window is open, OSResetSystem waits (up to SAVE_WAIT_SECS) and the power-button fallback waits
   (up to POWER_MAX_SECS) so a reset or power-off doesn't cut a save short. Calls nest. */
void OSSaveWindowBegin(void);
void OSSaveWindowEnd(void);
void OSResetSystem(s32 reset, u32 resetCode, s32 forceMenu);
u32 OSGetResetCode(void);
BOOL OSGetResetButtonState(void);
BOOL OSGetResetSwitchState(void);
void OSSetSaveRegion(void *start, void *end);
u32 OSSetBootDol(u32 dolOffset);

/* RESTART needs a relaunch the launcher provides (libogc has none); it gets the reset
   code and must not return. Unset: RESTART leaves to the console menu. */
extern void (*OSRestartHook)(u32 resetCode);
/* The reset code the launcher passes to a relaunched game (0 on a cold boot). */
extern u32 OSBootResetCode;
void DCFlushRange(void *start, u32 len);
void DCStoreRange(void *start, u32 len);
u32 VIGetDTVStatus(void);
void VIWaitForRetrace(void);
f32 PSVECMag(const guVector *v);
f32 PSVECDistance(const guVector *a, const guVector *b);
void C_VECReflect(const guVector *src, const guVector *normal, guVector *dst);
