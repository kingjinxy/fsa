#include <gccore.h>
#include <string.h>
#include "wii/relaunch.h"
#include "wii/sdk_shim.h"
extern const unsigned char _binary_b_dol_start[], _binary_b_dol_end[];
int main(void) {
    OSRelaunchFromMemory(_binary_b_dol_start, _binary_b_dol_end - _binary_b_dol_start);
    if (!OSRestartHook) for (;;) VIDEO_WaitVSync();
    memcpy((void *)0x80700000, "SAVEREGION-SURVIVES-RESET!!", 28);
    OSResetSystem(OS_RESET_RESTART, 0x1234, 0);
    for (;;) VIDEO_WaitVSync();
}
