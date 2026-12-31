/* src/wii/ds_host.c on its own, without the game, to tell its faults from the port's. Built twice by
   build.sh: on the loader's IOS, and reloading IOS21 first as FIX94/wii-ds-rom-sender does.
   Same SD files as the port; the log is sd:/fsa/ds_test.log. HOME or START quits. */
#include <fat.h>
#include <gccore.h>
#include <stdarg.h>
#include <stdio.h>
#include <wiiuse/wpad.h>

void ds_start(void);
void ds_stop(void);
void shim_active(void) {} /* dim.c's, which only the port has */

static FILE *log_file;
void __wrap_SYS_Report(const char *fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("%s", line);
    if (log_file) fputs(line, log_file), fflush(log_file);
}

int main(void) {
#ifdef IOS21
    IOS_ReloadIOS(21); /* before anything else opens IOS */
#endif
    VIDEO_Init();
    PAD_Init();
    WPAD_Init();
    GXRModeObj *mode = VIDEO_GetPreferredMode(NULL);
    void *xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
    console_init(xfb, 20, 20, mode->fbWidth - 40, mode->xfbHeight - 40, mode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(mode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();

    if (fatInitDefault()) log_file = fopen("sd:/fsa/ds_test.log", "a");
    SYS_Report("\n--- DS host test, IOS%d\n", (int)IOS_GetVersion());
    ds_start();
    for (;;) {
        PAD_ScanPads();
        WPAD_ScanPads();
        if ((PAD_ButtonsDown(0) & PAD_BUTTON_START) || (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME)) break;
        VIDEO_WaitVSync();
    }
    ds_stop();
    if (log_file) fclose(log_file);
    return 0;
}
