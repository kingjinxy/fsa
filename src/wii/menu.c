/* The port's own menu, before the game starts: 4:3 or 16:9, 480i or 480p. The choice is kept in
   sd:/fsa/video.txt and is where the menu starts next time. */
#include <gccore.h>
#include <ogc/conf.h>
#include <reent.h>
#include <stdio.h>
#include <string.h>
#include <sys/iosupport.h>
#include <wiiuse/wpad.h>

#define OPTIONS "sd:/fsa/video.txt"

extern u32 OSBootResetCode; /* sdk_shim.c */
u32 OSGetProgressiveMode(void);
void OSSetProgressiveMode(u32 mode);
BOOL OSGetResetButtonState(void);
void OSResetSystem(s32 reset, u32 code, s32 menu);
void *OSGetArenaHi(void); /* os_shim.c */
ssize_t __console_write(struct _reent *r, void *fd, const char *ptr, size_t len); /* libogc */

int port_wide;        /* the camera and the movies (tools/wii_patch.py) */
volatile int in_menu; /* diag.c: no frames are expected */

static void print(const char *s) { __console_write(NULL, NULL, s, strlen(s)); }

static void show(void *fb, int progressive) {
    GXRModeObj *mode = progressive ? &TVNtsc480Prog : &TVNtsc480IntDf;
    VIDEO_Configure(mode);
    VIDEO_SetNextFramebuffer(fb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (!progressive) VIDEO_WaitVSync();
}

/* After WPAD_Init and before main.c clears the game's memory, which the picture is in until then. */
void menu_run(const char *note) {
    VIDEO_Init();
    int cable = VIDEO_HaveComponentCable(), wide = CONF_GetAspectRatio() == CONF_ASPECT_16_9;
    int progressive = OSGetProgressiveMode(), was_wide = -1, was_progressive = -1;
    FILE *f = fopen(OPTIONS, "r");
    if (f) {
        if (fscanf(f, "%d %d", &was_wide, &was_progressive) == 2) wide = was_wide, progressive = was_progressive;
        fclose(f);
    }
    progressive = progressive && cable;

    if (!OSBootResetCode) { /* the game restarting itself keeps the choice */
        PAD_Init();
        in_menu = 1;
        void *fb = MEM_K0_TO_K1(((u32)OSGetArenaHi() - 640 * 480 * 2) & ~31u);
        /* the text screen takes over printf, which is the log's */
        const devoptab_t *out = devoptab_list[STD_OUT], *err = devoptab_list[STD_ERR];
        CON_Init(fb, 64, 64, 640, 480, 640 * 2);
        devoptab_list[STD_OUT] = out, devoptab_list[STD_ERR] = err;
        show(fb, progressive);
        for (int draw = 1;; draw = 0) {
            PAD_ScanPads();
            WPAD_ScanPads();
            u32 pad = 0, held = 0, remote = 0;
            for (int i = 0; i < 4; i++) pad |= PAD_ButtonsDown(i), held |= PAD_ButtonsHeld(i), remote |= WPAD_ButtonsDown(i);
            if (pad & (PAD_BUTTON_LEFT | PAD_BUTTON_RIGHT | PAD_BUTTON_UP | PAD_BUTTON_DOWN) ||
                remote & (WPAD_BUTTON_LEFT | WPAD_BUTTON_RIGHT | WPAD_BUTTON_UP | WPAD_BUTTON_DOWN |
                          WPAD_CLASSIC_BUTTON_LEFT | WPAD_CLASSIC_BUTTON_RIGHT | WPAD_CLASSIC_BUTTON_UP | WPAD_CLASSIC_BUTTON_DOWN))
                wide = !wide, draw = 1;
            if (cable && (pad & PAD_BUTTON_X || remote & (WPAD_BUTTON_MINUS | WPAD_CLASSIC_BUTTON_MINUS)))
                show(fb, progressive = !progressive), draw = 1;
            if (pad & (PAD_BUTTON_A | PAD_BUTTON_START) || remote & (WPAD_BUTTON_A | WPAD_BUTTON_2 | WPAD_CLASSIC_BUTTON_A)) break;
            OSGetResetButtonState(); /* the power button */
            u32 leave = PAD_TRIGGER_R | PAD_TRIGGER_Z | PAD_BUTTON_B | PAD_BUTTON_DOWN;
            if (remote & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME) || (held & leave) == leave) OSResetSystem(1, 0, 0);
            if (draw) {
                char text[512];
                snprintf(text, sizeof text,
                         "\x1b[2J\x1b[2;0HFOUR SWORDS ADVENTURES\n\n\n"
                         "Screen:  %s\n         D-pad to change\n\n"
                         "Video:   %s\n         %s\n\n\n"
                         "Press A to start\n\n\n%s",
                         wide ? " 4:3  [16:9]" : "[4:3]  16:9 ", progressive ? " 480i  [480p]" : "[480i]  480p ",
                         cable ? "X, or - on the Wii Remote, to change" : "480p needs a component cable", note);
                print(text);
            }
            VIDEO_WaitVSync();
        }
        VIDEO_SetBlack(TRUE);
        VIDEO_Flush();
        VIDEO_WaitVSync();
        VIDEO_WaitVSync();
        in_menu = 0;
    }
    if ((wide != was_wide || (cable && progressive != was_progressive)) && (f = fopen(OPTIONS, "w"))) {
        fprintf(f, "%d %d\n", wide, progressive);
        fclose(f);
    }
    port_wide = wide;
    OSSetProgressiveMode(progressive);
    SYS_Report("menu: %s, %s\n", wide ? "16:9" : "4:3", progressive ? "480p" : "480i");
}
