/* Seeing what went wrong on a console: a log on the card and a crash screen that fits the game's
   picture. wii_link.sh wraps the three functions below. */
#include <gccore.h>
#include <network.h>
#include <fat.h>
#include <poll.h>
#include <ogc/machine/processor.h>
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>
#include <tuxedo/ppc/exception.h>
#include <tuxedo/thread.h>

#define LOG "sd:/fsa/log.txt"

static FILE *log_file;
static volatile int log_dirty;

/* The card is written through once a second (a game message can come every frame), and on quitting. */
void diag_sync(void) {
    if (!log_file || !log_dirty) return;
    log_dirty = 0;
    fflush(log_file);
    fsync(fileno(log_file));
}

/* Syncs the log, and records where the game is when it stops running frames: a hang shows only a
   black or frozen screen. */
static volatile u32 diag_frames; /* PADRead calls: one a frame */
void shim_pad(const PADStatus *status); /* sdk_shim.c: the exit buttons */
/* Controller 1 recorded and played back, counted in PADRead calls. With sd:/fsa/record, each change
   is reported as "PAD <read> <buttons> <stick x y> <c-stick x y> <l r>"; those lines saved as
   sd:/fsa/replay.txt are played back in place of the controller. */
int record; /* also read by the game (tools/wii_patch.py): reseed at stage start */
static FILE *replay;
extern int gba_smooth; /* gba_si.c */
static void pad_replay(PADStatus *s) {
    static PADStatus now, next, last;
    static unsigned next_at, buttons;
    static int sx, sy, cx, cy, l, r;
    if (replay) {
        char line[80];
        while (next_at <= diag_frames) {
            now = next;
            if (!fgets(line, sizeof line, replay)) {
                SYS_Report("replay ended at read %u\n", (unsigned)diag_frames);
                fclose(replay);
                replay = NULL;
                return;
            }
            if (sscanf(line, "PAD %u %x %d %d %d %d %d %d", &next_at, &buttons, &sx, &sy, &cx, &cy, &l, &r) != 8)
                continue;
            next = (PADStatus){ .button = buttons, .stickX = sx, .stickY = sy, .substickX = cx, .substickY = cy,
                                .triggerL = l, .triggerR = r };
        }
        s[0] = now;
    }
    if (record && (s->button != last.button || s->stickX != last.stickX || s->stickY != last.stickY ||
                          s->substickX != last.substickX || s->substickY != last.substickY ||
                          s->triggerL != last.triggerL || s->triggerR != last.triggerR)) {
        last = *s;
        SYS_Report("PAD %u %x %d %d %d %d %d %d\n", (unsigned)diag_frames, s->button, s->stickX, s->stickY,
                   s->substickX, s->substickY, s->triggerL, s->triggerR);
    }
}
/* With fsa/record: the game state for tools/lockstep.py to compare with the original. The script builds
   the same lines from the GameCube's memory, so the two must be changed together. */
extern u8 *gGameRoot_8053AAF8, *gPlayerManager_8053AC90;
extern u8 lbl_80529DEC[];
#define WORD(p, off) (*(const u32 *)((const u8 *)(p) + (off)))
#define PTR(p, off) (*(u8 *const *)((const u8 *)(p) + (off)))
static void log_state(void) {
    static u32 mode, stage, level, start;
    const u8 *root = gGameRoot_8053AAF8;
    if (!root) return;
    u32 m = WORD(root, 0x4c), st = WORD(lbl_80529DEC, 0x118), lv = WORD(lbl_80529DEC, 0x11c);
    if (!start || m != mode || st != stage || lv != level) {
        mode = m, stage = st, level = lv, start = diag_frames;
        SYS_Report("SCENE %u %u %u %u\n", (unsigned)diag_frames, (unsigned)m, (unsigned)st, (unsigned)lv);
    }
    if ((diag_frames - start) % 60) return;
    u32 count = 0, hash = 2166136261u;
    const u8 *sub = PTR(root, 4), *actors = sub ? PTR(sub, 8) : NULL;
    for (u32 i = 0; actors && i < 0x400; i++) {
        const u8 *a = PTR(actors, 8 + 4 * i);
        if (!a) continue;
        const u32 words[] = {i, WORD(a, 0x1a0), WORD(a, 0xc), WORD(a, 0x10), WORD(a, 0x14), WORD(a, 0x108)};
        for (int k = 0; k < 6; k++) hash = (hash ^ words[k]) * 16777619u;
        count++;
    }
    SYS_Report("STATE %u seed %08x actors %u %08x\n", (unsigned)diag_frames, (unsigned)WORD(root, 0xb4),
               (unsigned)count, (unsigned)hash);
    for (int i = 0; gPlayerManager_8053AC90 && i < 4; i++) {
        const u8 *p = PTR(gPlayerManager_8053AC90, 4 + 4 * i);
        if (p)
            SYS_Report("PLAYER %u %d pos %08x %08x %08x state %u life %u layer %u\n", (unsigned)diag_frames, i,
                       (unsigned)WORD(p, 8), (unsigned)WORD(p, 0xc), (unsigned)WORD(p, 0x10),
                       (unsigned)WORD(p, 0x1240), (unsigned)WORD(p, 0xbfc), (unsigned)WORD(p, 0x3b4));
    }
}

u32 __real_PAD_Read(PADStatus *status);
u32 __wrap_PAD_Read(PADStatus *status) { /* wii_link.sh wraps the game's PADRead */
    u32 result = __real_PAD_Read(status);
    diag_frames++;
    pad_replay(status);
    if (record) log_state();
    shim_pad(status);
    return result;
}
static KThread *main_thread;
void shim_watch(void); /* sdk_shim.c */
static void *watch_thread(void *arg) {
    (void)arg;
    for (u32 seen = 0, still = 0;; seen = diag_frames) {
        sleep(1);
        still = diag_frames == seen ? still + 1 : 0;
        if (still == 10) {
            const PPCContext *c = &main_thread->ctx;
            SYS_Report("HANG after %u frames: pc %08x lr %08x\n", (unsigned)seen, (unsigned)c->pc, (unsigned)c->lr);
            const u32 *sp = (const u32 *)c->gpr[1];
            for (int i = 0; i < 16 && (u32)sp >= 0x80000000 && (u32)sp < 0x94000000; i++, sp = (const u32 *)sp[0])
                SYS_Report("HANG stack %08x\n", (unsigned)sp[1]);
        }
        diag_sync();
        shim_watch();
    }
    return NULL;
}

/* The log over Wi-Fi: with a file sd:/fsa/netlog on the card, a computer that connects to port
   NET_PORT gets everything reported so far, then each line as it comes (tools/wii_log.py). The
   buffers and the thread's stack are in MEM2; libogc puts its own network buffers there too. */
#define NET_PORT 4405
#define RING (64 * 1024)
#define STACK (16 * 1024)
static char *ring; /* NULL: off */
static volatile u32 ring_end; /* bytes ever written */

static void ring_add(const char *s) { /* any context */
    u32 level;
    _CPU_ISR_Disable(level);
    for (; ring && *s; s++) ring[ring_end++ % RING] = *s;
    _CPU_ISR_Restore(level);
}

static void *net_thread(void *arg) {
    (void)arg;
    s32 err;
    while ((err = net_init()) < 0) {
        SYS_Report("network not up yet (%d)\n", (int)err);
        sleep(2);
    }
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(NET_PORT);
    addr.sin_addr.s_addr = INADDR_ANY;
    s32 server = net_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (server < 0 || net_bind(server, (struct sockaddr *)&addr, sizeof addr) < 0 || net_listen(server, 1) < 0)
        return NULL;
    SYS_Report("log on port %d\n", NET_PORT);
    static char chunk[1024] ATTRIBUTE_ALIGN(32);
    for (;;) {
        u32 len = sizeof addr;
        s32 client = net_accept(server, (struct sockaddr *)&addr, &len);
        if (client < 0) {
            usleep(100000);
            continue;
        }
        for (u32 sent = ring_end > RING ? ring_end - RING : 0;;) {
            u32 n = ring_end - sent;
            if (!n) {
                /* a newcomer replaces the listener: the old one may be gone without a word */
                struct pollsd waiting = {server, POLLIN, 0};
                if (net_poll(&waiting, 1, 0) > 0) break;
                usleep(10000);
                continue;
            }
            if (n > sizeof chunk) n = sizeof chunk;
            for (u32 i = 0; i < n; i++) chunk[i] = ring[(sent + i) % RING];
            s32 did = net_write(client, chunk, n); /* fails once the computer has gone */
            if (did <= 0) break;
            sent += did;
        }
        net_close(client);
    }
}

/* Before quitting to the Homebrew Channel: hand everything back, or the next start can find the
   card, the network or the sound chip still in use. */
void diag_shutdown(void) {
    diag_sync();
    if (log_file) fclose(log_file);
    log_file = NULL;
    if (ring) net_deinit();
    ring = NULL;
    fatUnmount("sd:");
    fatUnmount("usb:");
    DSP_Halt(); /* the game's sound program is still running on it */
    DSP_Reset();
}

void diag_start(void) { /* from main(), after the card is mounted */
    static u8 watch_stack[8 * 1024] ATTRIBUTE_ALIGN(8);
    static lwp_t watch;
    main_thread = KThreadGetSelf();
    record = access("sd:/fsa/record", F_OK) == 0;
    replay = fopen("sd:/fsa/replay.txt", "r");
    gba_smooth = access("sd:/fsa/smooth", F_OK) == 0;
    LWP_CreateThread(&watch, watch_thread, NULL, watch_stack, sizeof watch_stack, LWP_PRIO_HIGHEST);
    SYS_Report("card mounted\n");
    if (access("sd:/fsa/netlog", F_OK) != 0) return;
    u32 level; /* take it from the bottom of MEM2's free space */
    _CPU_ISR_Disable(level);
    char *mem = (char *)(((u32)SYS_GetArena2Lo() + 31) & ~31u);
    SYS_SetArena2Lo(mem + RING + STACK);
    _CPU_ISR_Restore(level);
    ring = mem;
    lwp_t thread;
    LWP_CreateThread(&thread, net_thread, NULL, mem + RING, STACK, 80);
}

/* OSReport: to the USB Gecko as before, and to the log. */
void __real_SYS_Report(const char *fmt, ...);
void __wrap_SYS_Report(const char *fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    __real_SYS_Report("%s", line);
    ring_add(line);
    u32 msr;
    __asm__("mfmsr %0" : "=r"(msr));
    if (!(msr & 0x8000)) return; /* interrupts off: the card can't be written from here */
    if (!log_file) log_file = fopen(LOG, "w");
    if (log_file) {
        fputs(line, log_file);
        log_dirty = 1;
    }
}

void __real_VIDEO_Configure(const GXRModeObj *mode);
void __wrap_VIDEO_Configure(const GXRModeObj *mode) {
    SYS_Report("video mode %u, %u x %u, xfb %u\n", (unsigned)mode->viTVMode, mode->fbWidth, mode->xfbHeight,
               (unsigned)mode->xfbMode);
    __real_VIDEO_Configure(mode);
}

/* libogc's crash screen is 640 wide; shown with the game's 608-wide line length it shears into
   noise. This one is drawn 608 wide. */
void VIDEO_SetFramebuffer(void *fb);
void __VIClearFramebuffer(void *fb, u32 size, u32 color);
void __console_init(void *fb, int x, int y, int w, int h, int stride);
void __reload(void);
void kprintf(const char *fmt, ...);

void __wrap___libogc_panic(unsigned exid, PPCContext *ctx) {
    void *fb = (void *)0xC1700000; /* above the arena, as libogc's */
    GX_AbortFrame();
    VIDEO_SetFramebuffer(fb);
    __VIClearFramebuffer(fb, 640 * 480 * 2, COLOR_MAROON);
    __console_init(fb, 32, 32, 544, 384, 608 * 2);
    CON_EnableGecko(1, true);
    u32 dar;
    __asm__("mfspr %0,19" : "=r"(dar));
    kprintf("CRASH (exception %u)\n\n", exid);
    kprintf("PC %08x  LR %08x  DAR %08x\n", (unsigned)ctx->pc, (unsigned)ctx->lr, (unsigned)dar);
    for (int i = 0; i < 8; i++)
        kprintf("r%-2d %08x  r%-2d %08x  r%-2d %08x\n", i, (unsigned)ctx->gpr[i], i + 8, (unsigned)ctx->gpr[i + 8], i + 24,
                (unsigned)ctx->gpr[i + 24]);
    kprintf("\nstack:\n");
    const u32 *sp = (const u32 *)ctx->gpr[1];
    for (int i = 0; i < 12 && (u32)sp >= 0x80000000 && (u32)sp < 0x94000000; i++, sp = (const u32 *)sp[0])
        kprintf("%08x%s", (unsigned)sp[1], i % 4 == 3 ? "\n" : " ");
    kprintf("\n\nPhotograph this. Z or RESET leaves.\n");
    PAD_Init();
    for (;;) {
        for (volatile u32 d = 0; d < 2000000; d++) {}
        PAD_ScanPads();
        if (SYS_ResetButtonDown() || (PAD_ButtonsDown(0) & PAD_TRIGGER_Z)) __reload();
    }
}
