/* MODE 0: no power event (control, must not exit)
   MODE 1: event, then OSResetSystem: powers off at once
   MODE 2: event, then only polling: powers off after the grace period
   MODE 3: like 1, but a save window is open for 4 s: must wait for it
   MODE 4: like 2, but a save window is open for 8 s: must wait for it (and not past the cap)
   Busy loops: no VIDEO_Init here. */
#include <gccore.h>
#include <unistd.h>
#include "wii/sdk_shim.h"
static void hang(void) { for (;;) {} }
static void *writer(void *secs) {
    usleep((u32)secs * 1000000u);
    OSSaveWindowEnd();
    return NULL;
}
int main(void) {
    OSGetResetSwitchState(); /* hooks the callbacks */
#if MODE
#if MODE == 3 || MODE == 4
    lwp_t t;
    OSSaveWindowBegin();
    LWP_CreateThread(&t, writer, (void *)(MODE == 3 ? 4 : 8), NULL, 0, 64);
#endif
    SYS_DoPowerCB();
    if (!OSGetResetSwitchState()) hang(); /* the press must be reported once */
    if (OSGetResetSwitchState()) hang();  /* ... and then read as released */
#endif
#if MODE == 2 || MODE == 4
    for (;;) OSGetResetSwitchState();
#else
    OSResetSystem(OS_RESET_RESTART, 0, 0);
    hang();
#endif
}
