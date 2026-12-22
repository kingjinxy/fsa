/* The port's entry point: what the GameCube's boot did before the game's own main()
   (renamed to game_main at link time, src/game/tu_801344C0.cpp). */
#include <fat.h>
#include <ogc/consol.h>
#include <ogc/system.h>
#include <tuxedo/ppc/exception.h>
#include <tuxedo/thread.h>
#include <ogc/lwp.h>
#include <unistd.h>
#include <stdio.h>
#include "wii/os_shim.h"
#include "wii/relaunch.h"

int game_main(void);

/* Bring-up: keep the first crash's registers for a debugger and stop. (Reporting from here can
   fault again when the stack or heap is what broke, and recurse.) */
volatile u32 crash[36]; /* count, exception, pc, lr, faulting address, r0..r31 */
void __libogc_panic(unsigned exid, PPCContext *ctx) {
    if (!crash[0]++) {
        u32 dar;
        __asm__("mfspr %0,19" : "=r"(dar));
        crash[1] = exid, crash[2] = ctx->pc, crash[3] = ctx->lr, crash[4] = dar;
        for (int i = 0; i < 32; i++) crash[4 + i] = i ? ctx->gpr[i] : dar;
    }
    for (;;) {}
}

/* Bring-up: every few seconds, where the game's main thread is (its saved context). */
static KThread *mainThread;
static void *watchdog(void *arg) {
    (void)arg;
    for (int n = 0; n < 4; n++) {
        sleep(5);
        const PPCContext *c = &mainThread->ctx;
        SYS_Report("WATCH state %d pc %08x lr %08x\n", mainThread->state, (unsigned)c->pc, (unsigned)c->lr);
        const u32 *sp = (const u32 *)c->gpr[1];
        for (int i = 0; i < 12 && (u32)sp >= 0x80000000 && (u32)sp < 0x94000000; i++, sp = (const u32 *)sp[0])
            SYS_Report("WATCH frame %08x\n", (unsigned)sp[1]);
    }
    return NULL;
}

int main(void) {
    SYS_STDIO_Report(true); /* OSReport and panics go to the USB Gecko / Dolphin log */
    OSTimeInit();           /* the game reads the GameCube's clocks from low memory */
    if (!fatInitDefault()) printf("no SD card or USB drive\n");
    OSRelaunchInit(NULL);
    printf("starting the game\n");
    mainThread = KThreadGetSelf();
    static lwp_t dog;
    LWP_CreateThread(&dog, watchdog, NULL, NULL, 0x4000, LWP_PRIO_HIGHEST);
    return game_main();
}
