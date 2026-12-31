/* MODE 0: no power event (control, must not exit)
   MODE 1: event, then polling: powers off at once
   MODE 2: event, then OSResetSystem: powers off at once
   MODE 3: like 1, but a save window is open for 4 s: must wait for it
   MODE 4: like 2, but a save window is open for 4 s: must wait for it
   Busy loops. */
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
    VIDEO_Init(); /* quitting waits for a retrace */
    OSGetResetSwitchState(); /* hooks the callbacks */
#if MODE
#if MODE == 3 || MODE == 4
    lwp_t t;
    OSSaveWindowBegin();
    LWP_CreateThread(&t, writer, (void *)4, NULL, 0, 64);
#endif
    SYS_DoPowerCB();
#endif
#if MODE == 2 || MODE == 4
    OSResetSystem(OS_RESET_RESTART, 0, 0);
    hang();
#else
    for (;;) OSGetResetSwitchState();
#endif
}
