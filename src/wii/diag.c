/* Seeing what went wrong on a console: a log on the card and a crash screen that fits the game's
   picture. wii_link.sh wraps the three functions below. */
#include <gccore.h>
#include <network.h>
#include <fat.h>
#include <sdcard/gcsd.h>
#include <poll.h>
#include <ogc/machine/processor.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <tuxedo/ppc/exception.h>
#include <tuxedo/thread.h>
#include <tuxedo/sync.h>
#include <tuxedo/interrupt.h>
#include <ogc/lwp_watchdog.h>

#define LOG "sd:/fsa/log.txt"

/* With fsa/record: the run also goes into lockstep.bin inside a disc image prepared by
   tools/lockstep_disc.py, as the records tools/lockstep_hook.c reads in the original. */
enum { R_PAD = 1, R_SCENE, R_STATE, R_PLAYER };
typedef struct {
    u32 type, read, v[6];
} Record;
#define QUEUE 512 /* about 8 seconds' worth at most */
static Record queue[QUEUE];
static volatile u32 queued;
static u32 written, image_at, image_room; /* records; bytes */
static FILE *image; /* NULL: off */
static mutex_t image_lock;

static void emit(u32 type, u32 read, u32 v0, u32 v1, u32 v2, u32 v3, u32 v4, u32 v5) {
    if (!image) return;
    queue[queued % QUEUE] = (Record){type, read, {v0, v1, v2, v3, v4, v5}};
    queued++;
}

/* Appends what is queued, then an end record that the next append overwrites. */
static void image_sync(void) {
    static const Record end;
    if (!image) return;
    LWP_MutexLock(image_lock);
    u32 n = queued;
    if (image && n != written) {
        int ok = n - written <= QUEUE && 32 + (n + 1) * sizeof(Record) <= image_room &&
                 !fseek(image, image_at + 32 + written * sizeof(Record), SEEK_SET);
        for (; ok && written != n; written++) ok = fwrite(&queue[written % QUEUE], sizeof(Record), 1, image) == 1;
        ok = ok && fwrite(&end, sizeof end, 1, image) == 1 && !fflush(image) && !fsync(fileno(image));
        if (!ok) {
            fclose(image);
            image = NULL;
            SYS_Report("lockstep: stopped writing the disc image\n");
        }
    }
    LWP_MutexUnlock(image_lock);
}

/* Finds lockstep.bin in the image's file table and empties it. */
static int image_open(const char *path) {
    u32 boot[4], entry[3];
    char id[6];
    FILE *f = fopen(path, "r+b");
    if (!f) return 0;
    setvbuf(f, NULL, _IONBF, 0);
    u8 *fst = NULL;
    if (fread(id, 6, 1, f) == 1 && !memcmp(id, "G4SE01", 6) && !fseek(f, 0x420, SEEK_SET) &&
        fread(boot, sizeof boot, 1, f) == 1 && boot[2] > 12 && boot[2] < 0x100000 && (fst = malloc(boot[2] + 1)) &&
        !fseek(f, boot[1], SEEK_SET) && fread(fst, boot[2], 1, f) == 1) {
        fst[boot[2]] = 0;
        u32 count = ((u32 *)fst)[2];
        for (u32 i = 1; i < count && 12 * count < boot[2]; i++) {
            memcpy(entry, fst + 12 * i, 12);
            u32 name = 12 * count + (entry[0] & 0xFFFFFF);
            if (entry[0] >> 24 || name >= boot[2] || strcmp((char *)fst + name, "lockstep.bin")) continue;
            u8 head[64] = "FSL1";
            if (entry[2] >= sizeof head && !fseek(f, entry[1], SEEK_SET) && fwrite(head, sizeof head, 1, f) == 1 &&
                !fsync(fileno(f))) {
                image_at = entry[1], image_room = entry[2];
                image = f;
            }
        }
    }
    free(fst);
    if (!image) fclose(f);
    return image != NULL;
}

/* The front SD slot (for Nintendont), then an SD Gecko in either memory card slot (for Swiss). */
static void image_find(void) {
    static const char *const drives[] = {"sd", "carda", "cardb"};
    static const DISC_INTERFACE *const gecko[] = {NULL, &__io_gcsda, &__io_gcsdb};
    for (int i = 0; i < 3; i++) {
        char path[40];
        if (gecko[i] && !fatMountSimple(drives[i], gecko[i])) continue;
        snprintf(path, sizeof path, "%s:/games/G4SE01/game.iso", drives[i]);
        if (image_open(path)) {
            SYS_Report("lockstep: recording into %s\n", path);
            return;
        }
        if (gecko[i]) fatUnmount(drives[i]);
    }
    SYS_Report("lockstep: no patched disc image, only the log\n");
}

/* Reports go to memory only, so that no thread that reports waits for the card. In MEM2. */
#define RING (64 * 1024)
static char *ring; /* NULL: off */
static volatile int net_up, closing;
static volatile u32 ring_end; /* bytes ever written */

static void ring_add(const char *s) { /* any context */
    u32 level;
    _CPU_ISR_Disable(level);
    for (; ring && *s; s++) ring[ring_end++ % RING] = *s;
    _CPU_ISR_Restore(level);
}

static FILE *log_file;
static mutex_t card_lock;
static volatile int card_busy; /* for the hang report */

/* The card is written through once a second (a game message can come every frame), and on quitting. */
void diag_sync(void) {
    static u32 done;
    LWP_MutexLock(card_lock);
    card_busy = 1;
    image_sync();
    if (!log_file && !closing) log_file = fopen(LOG, "w");
    u32 end = ring_end;
    if (log_file && done != end) {
        if (end - done > RING) done = end - RING;
        for (; done != end; done++) fputc(ring[done % RING], log_file);
        fflush(log_file);
        fsync(fileno(log_file));
    }
    card_busy = 0;
    LWP_MutexUnlock(card_lock);
}
static void *card_thread(void *arg) {
    for (;;) sleep(1), diag_sync();
    return arg;
}

/* Records where the game is when it stops running frames: a hang shows only a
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
        emit(R_PAD, diag_frames, (u32)s->button << 16 | (u8)s->stickX << 8 | (u8)s->stickY,
             (u32)(u8)s->substickX << 24 | (u8)s->substickY << 16 | s->triggerL << 8 | s->triggerR, 0, 0, 0, 0);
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
        emit(R_SCENE, diag_frames, m, st, lv, WORD(root, 0xb4), 0, 0);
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
    u32 players = 0;
    for (int i = 0; gPlayerManager_8053AC90 && i < 4; i++)
        if (PTR(gPlayerManager_8053AC90, 4 + 4 * i)) players |= 1 << i;
    emit(R_STATE, diag_frames, WORD(root, 0xb4), count, hash, players, 0, 0);
    SYS_Report("STATE %u seed %08x actors %u %08x\n", (unsigned)diag_frames, (unsigned)WORD(root, 0xb4),
               (unsigned)count, (unsigned)hash);
    for (int i = 0; gPlayerManager_8053AC90 && i < 4; i++) {
        const u8 *p = PTR(gPlayerManager_8053AC90, 4 + 4 * i);
        if (!p) continue;
        emit(R_PLAYER | i << 16, diag_frames, WORD(p, 8), WORD(p, 0xc), WORD(p, 0x10), WORD(p, 0x1240), WORD(p, 0xbfc),
             WORD(p, 0x3b4));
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
extern KThread *s_firstThread; /* libogc's list */
void shim_watch(void); /* sdk_shim.c */
extern volatile int in_menu; /* menu.c */
/* From the timer interrupt, ten times a second. The card, the network, the sound and the Wii remote all go through
   IOS, so once its answers stop nothing can be logged: the crash screen tells. */
void __wrap___libogc_panic(unsigned exid, PPCContext *ctx);
enum { STUCK = 90, IOS_QUIET, IRQ_STORM, BAD_LOCK };
static const char *const why[] = { "STUCK: a thread keeps the processor", "IOS QUIET: the card hasn't answered for 8 s",
                                   "INTERRUPTS: one never ends", "LOCK: waiting with a lock that isn't held" };
#define IPC_CTRL (*(vu32 *)0xCD000004)  /* 0x14: an answer, 0x22: a request taken */
#define IPC_FLAG (*(vu32 *)0xCD000030)  /* 0x40000000: its interrupt */
static volatile u32 missed, busy;
static volatile u64 beaten;
static void beat(KTickTask *t) {
    (void)t;
    beaten = gettime();
    if (closing) return;
    busy = card_busy ? busy + 1 : 0;
    if (busy > 80) __wrap___libogc_panic(IOS_QUIET, &main_thread->ctx);
    if (++missed > 80) __wrap___libogc_panic(STUCK, &KThreadGetSelf()->ctx);
}
/* An interrupt that comes back at once keeps even the timer's away. */
void __real_KIrqDispatch(unsigned exid);
void __wrap_KIrqDispatch(unsigned exid) {
    __real_KIrqDispatch(exid);
    if (beaten && !closing && diff_sec(beaten, gettime()) > 8) __wrap___libogc_panic(IRQ_STORM, &KThreadGetSelf()->ctx);
}
/* state 2 can run, 3 waits, 4 waits for a lock */
static void list_threads(const char *tag) {
    for (const KThread *t = s_firstThread; t; t = t->next) {
        const PPCContext *c = &t->ctx;
        SYS_Report("%s %s %08x: state %d prio %d token %08x pc %08x lr %08x\n", tag, t == main_thread ? "main" : "thread",
                   (unsigned)t, t->state, t->prio, (unsigned)t->wait.token, (unsigned)c->pc, (unsigned)c->lr);
        if (t->state == KTHR_STATE_WAITING_MUTEX) SYS_Report("%s  lock held by %08x\n", tag, *(const unsigned *)t->wait.token);
        const u32 *sp = (const u32 *)c->gpr[1];
        for (int i = 0; i < 16 && (u32)sp >= 0x80000000 && (u32)sp < 0x94000000; i++, sp = (const u32 *)sp[0])
            SYS_Report("%s  stack %08x\n", tag, (unsigned)sp[1]);
    }
}
static void *watch_thread(void *arg) {
    static KTickTask timer;
    (void)arg;
    KTickTaskStart(&timer, beat, PPCMsToTicks(100), PPCMsToTicks(100));
    for (u32 seen = 0, still = 0;; seen = diag_frames) {
        sleep(1);
        missed = 0;
        still = diag_frames == seen && !in_menu ? still + 1 : 0;
        if (still == 10) {
            SYS_Report("HANG after %u frames, card %s\n", (unsigned)seen, card_busy ? "busy" : "idle");
            list_threads("HANG");
        }
        shim_watch();
    }
    return NULL;
}

/* The log over Wi-Fi: with a file sd:/fsa/netlog on the card, a computer that connects to port
   NET_PORT gets everything reported so far, then each line as it comes (tools/wii_log.py). The
   buffers and the thread's stack are in MEM2; libogc puts its own network buffers there too. */
#define NET_PORT 4405
#define STACK (16 * 1024)
static void *net_thread(void *arg) {
    (void)arg;
    s32 err;
    while (!closing && (err = net_init()) < 0) {
        SYS_Report("network not up yet (%d)\n", (int)err);
        sleep(2);
    }
    if (closing) return NULL;
    net_up = 1;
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

/* Before leaving: close and unmount what is open. libogc resets the sound chip and IOS after. */
void diag_shutdown(void) {
    closing = 1;
    diag_sync();
    if (image) {
        LWP_MutexLock(image_lock);
        fclose(image);
        image = NULL;
        LWP_MutexUnlock(image_lock);
    }
    LWP_MutexLock(card_lock);
    if (log_file) fclose(log_file);
    log_file = NULL;
    LWP_MutexUnlock(card_lock);
    if (net_up) net_deinit();
    fatUnmount("carda:");
    fatUnmount("cardb:");
    fatUnmount("sd:");
    fatUnmount("usb:");
}

void diag_start(void) { /* from main(), after the card is mounted */
    static u8 watch_stack[8 * 1024] ATTRIBUTE_ALIGN(8);
    static u8 card_stack[16 * 1024] ATTRIBUTE_ALIGN(8);
    static lwp_t watch, card;
    LWP_MutexInit(&card_lock, false);
    main_thread = KThreadGetSelf();
    remove("sd:/fsa/log_prev.txt"); /* the last run's log survives one restart */
    rename(LOG, "sd:/fsa/log_prev.txt");
    record = access("sd:/fsa/record", F_OK) == 0;
    replay = fopen("sd:/fsa/replay.txt", "r");
    gba_smooth = access("sd:/fsa/smooth", F_OK) == 0;
    if (record) {
        LWP_MutexInit(&image_lock, false);
        image_find();
    }
    u32 level; /* take it from the bottom of MEM2's free space */
    _CPU_ISR_Disable(level);
    char *mem = (char *)(((u32)SYS_GetArena2Lo() + 31) & ~31u);
    SYS_SetArena2Lo(mem + RING + STACK);
    _CPU_ISR_Restore(level);
    ring = mem;
    SYS_Report("card mounted\n");
    LWP_CreateThread(&watch, watch_thread, NULL, watch_stack, sizeof watch_stack, LWP_PRIO_HIGHEST);
    LWP_CreateThread(&card, card_thread, NULL, card_stack, sizeof card_stack, 80);
    if (access("sd:/fsa/netlog", F_OK) != 0) return;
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
}

void __real_KCondVarWait(KCondVar *cv, KMutex *m);
void __wrap_KCondVarWait(KCondVar *cv, KMutex *m) {
    if (m->owner == KThreadGetSelf()) {
        __real_KCondVarWait(cv, m);
        return;
    }
    u32 level;
    _CPU_ISR_Disable(level);
    (void)level;
    KThreadGetSelf()->ctx.lr = (u32)__builtin_return_address(0);
    __wrap___libogc_panic(BAD_LOCK, &KThreadGetSelf()->ctx);
}

/* libogc stops the processor when a thread releases a lock that isn't its own. Say who did; the lock stays held. */
void __real_KMutexUnlock(KMutex *m);
void __wrap_KMutexUnlock(KMutex *m) {
    if (m->owner == KThreadGetSelf()) {
        __real_KMutexUnlock(m);
        return;
    }
    SYS_Report("LOCK %08x of %08x released by %08x from %08x\n", (unsigned)m, (unsigned)m->owner, (unsigned)KThreadGetSelf(),
               (unsigned)__builtin_return_address(0));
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
    if (exid < STUCK) kprintf("CRASH (exception %u)\n\n", exid);
    else
        kprintf("%s\nIPC %08x flag %08x mask %08x PI %08x card %u\n", why[exid - STUCK], (unsigned)IPC_CTRL,
                (unsigned)IPC_FLAG, (unsigned)*(vu32 *)0xCD000034, (unsigned)*(vu32 *)0xCC003000,
                (unsigned)busy);
    kprintf("PC %08x  LR %08x  DAR %08x\n", (unsigned)ctx->pc, (unsigned)ctx->lr, (unsigned)dar);
    int n = 0;
    if (exid >= STUCK) /* the threads: state, priority, where */
        for (const KThread *t = s_firstThread; t && n < 24; t = t->next, n++)
            kprintf("%d %3d %08x %08x%s", t->state, t->prio, (unsigned)t->ctx.pc, (unsigned)t->ctx.lr, n & 1 ? "\n" : "   ");
    else for (int i = 0; i < 8; i++)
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
