/* The port's entry point: what the GameCube's boot did before the game's own main()
   (renamed to game_main at link time, src/game/tu_801344C0.cpp). */
#include <fat.h>
#include <ogc/ios.h>
#include <ogc/system.h>
#include <wiiuse/wpad.h>
#include <stdio.h>
#include <string.h>
#include "wii/dvd_shim.h"
#include "wii/os_shim.h"
#include "wii/relaunch.h"

extern struct __argv *__system_argv;
extern u32 OSBootResetCode; /* sdk_shim.c */
void *OSGetArenaLo(void);   /* os_shim.c */
void *OSGetArenaHi(void);

/* The SDK's OSInit, before main(), zeroed the free memory (libs/sdk/dolphin/os/OS.c ClearArena),
   and the game counts on it. Whatever ran before has left its own there. After a restart the
   save region stays. */
static void clear_arena(void) {
    u8 *lo = OSGetArenaLo(), *hi = OSGetArenaHi(), *keep = (u8 *)0x80700000;
    if (!OSBootResetCode || keep < lo || keep + 32 > hi) {
        memset(lo, 0, hi - lo);
        return;
    }
    memset(lo, 0, keep - lo);
    memset(keep + 32, 0, hi - (keep + 32));
}
void shim_active(void); /* dim.c */
/* For the HOME button only (the game reads GameCube controllers). sdk_shim.c calls these. */
int wiimote_home(void) {
    u32 held = 0;
    WPAD_ScanPads();
    for (int i = 0; i < 4; i++) held |= WPAD_ButtonsHeld(i);
    if (held) shim_active();
    return (held & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) != 0;
}
void wiimote_stop(void) { WPAD_Shutdown(); }
int game_main(void);
void diag_start(void); /* diag.c */
void ds_start(void);   /* ds_host.c */
const char *card_import(u8 *mem); /* card_import.c */
void menu_run(const char *note);  /* menu.c */

int main(void) {
    SYS_STDIO_Report(true); /* OSReport and panics go to the USB Gecko / Dolphin log */
    dvd_disc_init();
    OSTimeInit();           /* the game reads the GameCube's clocks from low memory */
    if (!fatInitDefault()) printf("no SD card or USB drive\n");
    OSRelaunchInit(NULL);
    diag_start();
    /* what a launcher other than the Homebrew Channel leaves differs: record it */
    SYS_Report("starting the game: IOS%d rev %d, %s\n", (int)IOS_GetVersion(), (int)IOS_GetRevision(),
               __system_argv->argc > 0 ? __system_argv->argv[0] : "no path from the loader");
    /* both work in the game's memory, which is claimed here and cleared after them */
    const char *note = OSBootResetCode ? "" : card_import((u8 *)(((u32)OSGetArenaHi() - 0x20000) & ~31u));
    WPAD_Init(); /* after the game has claimed MEM1: what this allocates comes from MEM2 */
    menu_run(note);
    clear_arena();
    ds_start();
    return game_main();
}
