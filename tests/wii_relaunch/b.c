#include <gccore.h>
#include <string.h>
#include "wii/relaunch.h"
#include "wii/sdk_shim.h"
static int initialized = 0x1234ABCD;
int main(void) {
    OSRelaunchInit(NULL);
    int ok = OSGetResetCode() == 0x1234 && initialized == 0x1234ABCD
          && !memcmp((void *)0x80700000, "SAVEREGION-SURVIVES-RESET!!", 28);
    if (ok) SYS_ResetSystem(SYS_POWEROFF, 0, 0);
    for (;;) VIDEO_WaitVSync();
}
