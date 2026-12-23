/* The port's entry point: what the GameCube's boot did before the game's own main()
   (renamed to game_main at link time, src/game/tu_801344C0.cpp). */
#include <fat.h>
#include <ogc/system.h>
#include <stdio.h>
#include "wii/os_shim.h"
#include "wii/relaunch.h"

int game_main(void);
void diag_start(void); /* diag.c */

int main(void) {
    SYS_STDIO_Report(true); /* OSReport and panics go to the USB Gecko / Dolphin log */
    OSTimeInit();           /* the game reads the GameCube's clocks from low memory */
    if (!fatInitDefault()) printf("no SD card or USB drive\n");
    OSRelaunchInit(NULL);
    diag_start();
    SYS_Report("starting the game\n");
    return game_main();
}
