/* Compiled against the SDK headers the game uses (not libogc's): OS_TIMER_CLOCK reads __OSBusClock,
   which only the linker defines (src/wii/hw_symbols.ld). */
#include "dolphin/os.h"
int probe_game_clock(void) {
    return OS_TIMER_CLOCK == 40500000u && OS_CORE_CLOCK == 486000000u && OS_BUS_CLOCK == 162000000u;
}
