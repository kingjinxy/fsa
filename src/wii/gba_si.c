/* What the SDK's GBA library (libs/sdk/dolphin/gba) needs under it. libogc owns the serial
   interface (its PAD driver uses it), so SITransfer is an adapter onto libogc's. */
#include <ogc/irq.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/si.h>
#include <ogc/system.h>
#include "wii/os_shim.h"

typedef struct OSContext OSContext;
typedef void (*SdkSICallback)(s32 chan, u32 error, OSContext *context);
static SdkSICallback callbacks[4];

/* The on-screen GBA view at full rate (tools/wii_patch.py); diag.c turns it on. */
int gba_smooth;
unsigned char gba_full[4];

/* For the log: each transfer's time from request to answer (the library's delay included). */
static struct { u64 start; u32 count, bytes, us, max; } si[4];
static struct { u32 frames, fit, sum, max; } sprites[4];

static void done(s32 chan, u32 error) {
    u32 us = diff_usec(si[chan].start, gettime());
    si[chan].count++;
    si[chan].us += us;
    if (us > si[chan].max) si[chan].max = us;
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
    if (ok) {
        si[chan].start = gettime();
        si[chan].bytes += outLen + inLen;
    } else {
        callbacks[chan] = previous;
    }
    IRQ_Restore(level);
    return ok;
}

/* Called by the game once per player per frame (tools/wii_patch.py): how many sprites the
   player's GBA screen wants and how many a record holds. Reports every 60 frames. */
void gba_stats(int player, int linked, int wanted, int capacity) {
    static int frames, cap;
    if (linked || wanted) {
        sprites[player].frames++;
        sprites[player].fit += wanted <= capacity;
        sprites[player].sum += wanted;
        if ((u32)wanted > sprites[player].max) sprites[player].max = wanted;
        cap = capacity;
    }
    if (player != 3 || ++frames < 60) return;
    frames = 0;
    for (int p = 0; p < 4; p++) {
        u32 level = IRQ_Disable();
        u32 count = si[p].count, bytes = si[p].bytes, us = si[p].us, max = si[p].max;
        si[p].count = si[p].bytes = si[p].us = si[p].max = 0;
        IRQ_Restore(level);
        if (count)
            SYS_Report("gba port %d: %u transfers, %u bytes, %u us average, %u us longest\n", p + 1,
                       count, bytes, us / count, max);
        if (sprites[p].max)
            SYS_Report("gba sprites player %d: %u frames, %u fit in %d, %u average, %u most\n", p + 1,
                       sprites[p].frames, sprites[p].fit, cap, sprites[p].sum / sprites[p].frames, sprites[p].max);
        sprites[p].frames = sprites[p].fit = sprites[p].sum = sprites[p].max = 0;
    }
}

u32 SIGetTypeAsync(s32 chan, SICallback cb) { return SI_GetTypeAsync(chan, cb); }

/* libogc's alarms and scheduler need no setup or nudge. */
void OSInitAlarm(void) {}
void __OSReschedule(void) {}
/* The GBA library only registers one to stop its callbacks during a reset, and OSResetSystem
   restarts or powers off without running them. */
void OSRegisterResetFunction(void *info) { (void)info; }
