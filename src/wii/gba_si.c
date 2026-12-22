/* What the SDK's GBA library (libs/sdk/dolphin/gba) needs under it. libogc owns the serial
   interface (its PAD driver uses it), so SITransfer is an adapter onto libogc's. */
#include <ogc/irq.h>
#include <ogc/si.h>
#include "wii/os_shim.h"

typedef struct OSContext OSContext;
typedef void (*SdkSICallback)(s32 chan, u32 error, OSContext *context);
static SdkSICallback callbacks[4];

static void done(s32 chan, u32 error) {
    SdkSICallback cb = callbacks[chan];
    callbacks[chan] = NULL;
    if (cb) cb(chan, error, OSGetCurrentContext());
}

/* delay is in the game's (GameCube) timer ticks; libogc takes microseconds. */
BOOL SITransfer(s32 chan, void *out, u32 outLen, void *in, u32 inLen, SdkSICallback cb, OSTime delay) {
    u32 level = IRQ_Disable();
    SdkSICallback previous = callbacks[chan];
    callbacks[chan] = cb;
    BOOL ok = SI_Transfer(chan, out, outLen, in, inLen, done, (u32)OSTicksToMicroseconds(delay));
    if (!ok) callbacks[chan] = previous;
    IRQ_Restore(level);
    return ok;
}

u32 SIGetTypeAsync(s32 chan, SICallback cb) { return SI_GetTypeAsync(chan, cb); }

/* libogc's alarms and scheduler need no setup or nudge. */
void OSInitAlarm(void) {}
void __OSReschedule(void) {}
/* The GBA library only registers one to stop its callbacks during a reset, and OSResetSystem
   restarts or powers off without running them. */
void OSRegisterResetFunction(void *info) { (void)info; }
