// The DS program's ARM9 half: the GBA program's picture on the top screen, the state of the link below.
#include <calico.h>
#include <nds.h>
#include <stdio.h>
#include "gba.h"

static Shared s_shared;

int main(void) {
    static const char* const names[] = { "looking for the Wii", "joining", "joining", "joining", "linked", "no calibration data" };
    defaultExceptionHandler();
    consoleDemoInit();
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    lcdMainOnTop();
    DC_FlushRange(&s_shared, sizeof s_shared);
    volatile Shared* sh = (volatile Shared*)((u32)&s_shared + 0x400000);
    gbaStart(sh);
    pxiWaitRemote(PxiChannel_User0);
    pxiSend(PxiChannel_User0, (u32)&s_shared - MM_MAINRAM);
    u32 linked = 0; // frames since it last joined
    for (u32 frame = 0; pmMainLoop(); frame++) {
        threadWaitForVBlank();
        gbaVBlank();
        linked = sh->state == ST_LINKED ? linked + 1 : 0;
        if (frame % 30) continue;
        printf("\x1b[0;0HFour Swords Adventures\n\n%-20s\nsignal %lu   \nlinks lost %lu (%lu, %lu)   \n\n", names[sh->state],
               sh->rssi, sh->fails, sh->fail_state, sh->fail_code);
        u32 s = linked * 10ull / 598; // 59.8 a second
        printf("connected %lu:%02lu:%02lu   \n\n", s / 3600, s / 60 % 60, s % 60);
        printf("received %lu KB   \nwaiting %lu   \nstarts %lu  records %lu   \ndropped %lu   \n%s\n", sh->in / 1024,
               sh->in - sh->out, gbaState.boots, gbaState.records, gbaState.drops,
               gbaState.unknown ? "not the USA version's program" : "");
    }
    return 0;
}
