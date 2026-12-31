/* Burn-in reduction, which the GameCube original doesn't have: with the Wii's setting on, the picture
   goes to half brightness after five minutes without input, as far as I know the Wii SDK's delay.
   Darkened in the copy to the screen, whose filter weights add to 64 at full brightness. */
#include <gccore.h>
#include <ogc/conf.h>
#include <ogc/lwp_watchdog.h>
#include <string.h>

#define IDLE_SECS (5 * 60)

static volatile u64 active; /* when input was last seen */
void shim_active(void) { active = gettime(); }

void __real_GX_SetCopyFilter(u8 aa, const u8 pattern[12][2], u8 vf, const u8 vfilter[7]);
void __real_GX_CopyDisp(void *dest, u8 clear);

/* what the game last asked for */
static u8 last_aa, last_vf, last_pattern[12][2], last_vfilter[7] = { 0, 0, 21, 22, 21, 0, 0 };
static int set;

void __wrap_GX_SetCopyFilter(u8 aa, const u8 pattern[12][2], u8 vf, const u8 vfilter[7]) {
    last_aa = aa, last_vf = vf, set = 1;
    if (aa) memcpy(last_pattern, pattern, sizeof last_pattern);
    if (vf) memcpy(last_vfilter, vfilter, sizeof last_vfilter);
    __real_GX_SetCopyFilter(aa, pattern, vf, vfilter);
}

void __wrap_GX_CopyDisp(void *dest, u8 clear) {
    static int on = -1;
    if (on < 0) on = CONF_GetScreenSaverMode() == 1, shim_active();
    if (!on || !set || ticks_to_secs(gettime() - active) < IDLE_SECS) {
        __real_GX_CopyDisp(dest, clear);
        return;
    }
    static const u8 plain[7] = { 0, 0, 21, 22, 21, 0, 0 };
    u8 half[7];
    for (int i = 0; i < 7; i++) half[i] = (last_vf ? last_vfilter[i] : plain[i]) / 2;
    __real_GX_SetCopyFilter(last_aa, last_pattern, GX_TRUE, half);
    __real_GX_CopyDisp(dest, clear);
    __real_GX_SetCopyFilter(last_aa, last_pattern, last_vf, last_vfilter);
}
