/* Lockstep checker that runs inside the original game (USA G4SE01), added to a disc image by
   tools/lockstep_disc.py. It reads the Wii port's run from lockstep.bin on the disc, feeds its
   controller 1 inputs to the game, compares the game state (as log_state() in src/wii/diag.c
   records it) and stops with the difference on screen. With no data the game plays normally.
   tools/lockstep.py does the same from the PC; keep the matching rules in step. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

enum { R_END, R_PAD, R_SCENE, R_STATE, R_PLAYER };
/* type's high half is the player number.
   PAD: buttons, sticks, triggers. SCENE: mode, stage, level, seed.
   STATE: seed, actors, hash, players present. PLAYER: x, y, z, state, life, layer. */
typedef struct {
    u32 type, read, v[6];
} Record;

#define MAGIC 0x46534C31 /* "FSL1", then 28 bytes of zeros, then the records */
#define BUF 0x2000

int DVDOpen(const char *name, void *file);
int DVDReadPrio(void *file, void *addr, int len, int offset, int prio);
u32 PADRead(void *status);
void DCStoreRange(void *addr, u32 len);

extern u8 *gGameRoot_8053AAF8, *gPlayerManager_8053AC90;
extern u8 lbl_80529DEC[];

#define WORD(p, off) (*(u32 *)((u8 *)(p) + (off)))
#define PTR(p, off) (*(u8 **)((u8 *)(p) + (off)))

u32 ls_active; /* read by the stage reseed in the trampoline below */
struct {
    u32 reads, stopped, differences;
} ls_status;

static u8 file[0x3C] __attribute__((aligned(32)));
static u8 buf[BUF] __attribute__((aligned(32)));
static u32 length, offset, have, pos;

/* createModeScreen_80135020(this, mode): entering a stage (mode 7) starts from seed 12345, as the
   port does. Replaces the function's first instruction. */
asm(".text\n.globl ls_mode\nls_mode:\n"
    "  cmpwi 4,7\n  bne 1f\n"
    "  lis 12,ls_active@ha\n  lwz 12,ls_active@l(12)\n  cmpwi 12,0\n  beq 1f\n"
    "  li 12,12345\n  stw 12,0xb4(3)\n"
    "1: stwu 1,-0x20(1)\n"
    "  b createModeScreen_resume\n");

/* 3x5 font, top row in the high bits: 0-9, A-Z, then space - . : + */
static const u16 font[] = {
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF,
    0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x126A,
    0x5BAD, 0x4927, 0x5FED, 0x6B6D, 0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492,
    0x5B6F, 0x5B6A, 0x5BFD, 0x5AAD, 0x5A92, 0x72A7, 0x0000, 0x01C0, 0x0002, 0x0410, 0x05D0,
};

/* YUY2, 640 x 480, two pixels to a word: uncached 16-bit stores to MEM1 don't work on this hardware
   (the whole register lands in the word). */
static volatile u32 *xfb;
static int col, row;

static void put(char c) {
    int g = c >= '0' && c <= '9'   ? c - '0'
            : c >= 'A' && c <= 'Z' ? c - 'A' + 10
            : c >= 'a' && c <= 'z' ? c - 'a' + 10
            : c == '-'             ? 37
            : c == '.'             ? 38
            : c == ':'             ? 39
            : c == '+'             ? 40
                                   : 36;
    if (c == '\n' || col >= 40) col = 0, row++;
    if (c == '\n' || row >= 20) return;
    for (int y = 0; y < 24; y++)
        for (int x = 0; x < 8; x++) {
            int on = x < 6 && y < 20 && (font[g] >> (14 - (y / 4 * 3 + x / 2)) & 1);
            xfb[(row * 24 + y) * 320 + col * 8 + x] = on ? 0xEB80EB80 : 0x10801080;
        }
    col++;
}

static void text(const char *s) {
    while (*s) put(*s++);
}

static void hex(u32 v) {
    for (int i = 28; i >= 0; i -= 4) put("0123456789ABCDEF"[v >> i & 15]);
}

static void dec(u32 v) {
    if (v >= 10) dec(v / 10);
    put('0' + v % 10);
}

/* Takes the screen and, once the message is up, never returns. */
static void screen(const char *title) {
    u32 msr, reg = *(volatile u32 *)0xCC00201C;
    asm volatile("mfmsr %0" : "=r"(msr));
    asm volatile("mtmsr %0" : : "r"(msr & ~0x8000)); /* interrupts off: nothing redraws */
    /* let the GPU finish a frame copy already queued, or it lands on top of the text */
    u32 t0, t;
    asm volatile("mftb %0" : "=r"(t0));
    do asm volatile("mftb %0" : "=r"(t));
    while (t - t0 < 8100000); /* 0.2 s */
    u32 addr = reg & 0xFFFFFF;
    if (reg & 0x10000000) addr <<= 5;
    xfb = (volatile u32 *)(0xC0000000 | addr);
    for (int i = 0; i < 320 * 480; i++) xfb[i] = 0x10801080;
    col = 1, row = 1;
    text("LOCKSTEP ");
    text(title);
    text("\n\n READ ");
    dec(ls_status.reads);
}

__attribute__((noreturn)) void ls_halt(void) {
    ls_status.stopped = 1;
    DCStoreRange(&ls_status, sizeof ls_status);
    for (;;) {}
}

/* The next record, without taking it; R_END past the last one or if the disc can't be read. */
static const Record *peek(void) {
    static const Record end = {R_END};
    if (pos == have) {
        u32 want = length - offset < BUF ? length - offset : BUF;
        if (!want || DVDReadPrio(file, buf, want, offset, 2) < 0) return &end;
        offset += want;
        have = want;
        pos = 0;
    }
    return (const Record *)(buf + pos);
}

static void take(void) { pos += sizeof(Record); }

static int open(void) {
    if (!DVDOpen("lockstep.bin", file)) return 0;
    length = WORD(file, 0x34) & ~31u;
    if (length < 64 || DVDReadPrio(file, buf, 32, 0, 2) < 0 || WORD(buf, 0) != MAGIC) return 0;
    offset = 32;
    return peek()->type != R_END;
}

static void stop_at(const Record *want, const u32 *got, u32 port, const u32 *scene) {
    static const char *const names[][6] = {{"SEED", "ACTORS", "HASH", "PLAYERS"},
                                           {"X", "Y", "Z", "STATE", "LIFE", "LAYER"}};
    int player = (want->type & 0xFFFF) == R_PLAYER;
    ls_status.differences = 1;
    screen("DRIFT");
    text("  PORT READ ");
    dec(port);
    text("\n SCENE ");
    dec(scene[0]), put(' '), dec(scene[1]), put(' '), dec(scene[2]);
    text("\n\n ");
    if (player) text("PLAYER "), dec(want->type >> 16);
    else text("GAME STATE");
    text("\n\n         PORT     ORIGINAL\n");
    for (int i = 0; i < (player ? 6 : 4); i++) {
        text(want->v[i] == got[i] ? "  " : " +");
        text(names[player][i]);
        while (col < 9) put(' ');
        hex(want->v[i]), put(' '), hex(got[i]), put('\n');
    }
    ls_halt();
}

static void compare(const Record *want, u32 port, const u32 *scene) {
    u32 got[6] = {0};
    const u8 *root = gGameRoot_8053AAF8, *manager = gPlayerManager_8053AC90;
    int n = 4;
    if ((want->type & 0xFFFF) == R_STATE) {
        u8 *sub = PTR(root, 4), *actors = sub ? PTR(sub, 8) : 0;
        u32 count = 0, hash = 2166136261u, players = 0;
        for (u32 i = 0; actors && i < 0x400; i++) {
            u8 *a = PTR(actors, 8 + 4 * i);
            if (!a) continue;
            const u32 words[] = {i, WORD(a, 0x1a0), WORD(a, 0xc), WORD(a, 0x10), WORD(a, 0x14), WORD(a, 0x108)};
            for (int k = 0; k < 6; k++) hash = (hash ^ words[k]) * 16777619u;
            count++;
        }
        for (int i = 0; manager && i < 4; i++)
            if (PTR(manager, 4 + 4 * i)) players |= 1 << i;
        got[0] = WORD(root, 0xb4), got[1] = count, got[2] = hash, got[3] = players;
    } else {
        u8 *p = manager ? PTR(manager, 4 + 4 * (want->type >> 16)) : 0;
        if (p)
            got[0] = WORD(p, 8), got[1] = WORD(p, 0xc), got[2] = WORD(p, 0x10), got[3] = WORD(p, 0x1240),
            got[4] = WORD(p, 0xbfc), got[5] = WORD(p, 0x3b4);
        n = 6;
    }
    for (int i = 0; i < n; i++)
        if (got[i] != want->v[i]) stop_at(want, got, port, scene);
}

/* Replaces JUTGamePad::read's call to PADRead. */
u32 ls_padread(u8 *status) {
    static u32 opened, first = 1, scene[3], anchor, start;
    static u32 pad[2]; /* buttons, sticks and triggers, as PADStatus lays them out */
    u32 result = PADRead(status);
    if (!opened) opened = 1, ls_active = open();
    if (!ls_active) return result;
    u32 n = ++ls_status.reads;
    const Record *r;
    const u8 *root = gGameRoot_8053AAF8;
    if (root) {
        u32 now[3] = {WORD(root, 0x4c), WORD(lbl_80529DEC, 0x118), WORD(lbl_80529DEC, 0x11c)};
        if (first || now[0] != scene[0] || now[1] != scene[1] || now[2] != scene[2]) {
            /* skip to the port's next scene, keeping up with the controller */
            while ((r = peek())->type != R_SCENE && r->type != R_END) {
                if (r->type == R_PAD) pad[0] = r->v[0], pad[1] = r->v[1];
                take();
            }
            if (r->type == R_END || r->v[0] != now[0] || r->v[1] != now[1] || r->v[2] != now[2]) {
                ls_status.differences = 1;
                screen("DRIFT");
                text("\n\n ORIGINAL ENTERS SCENE ");
                dec(now[0]), put(' '), dec(now[1]), put(' '), dec(now[2]);
                text("\n PORT ");
                if (r->type == R_END) text("NEVER LEFT THE LAST ONE");
                else text("ENTERS "), dec(r->v[0]), put(' '), dec(r->v[1]), put(' '), dec(r->v[2]);
                ls_halt();
            }
            first = 0;
            scene[0] = now[0], scene[1] = now[1], scene[2] = now[2];
            anchor = n, start = r->read;
            /* load times differ, so each scene starts from the port's seed */
            WORD(root, 0xb4) = r->v[3];
            take();
        }
    }
    u32 port = first ? n : start + n - anchor, ahead = 0;
    while ((r = peek())->type != R_END && r->read <= port) {
        u32 type = r->type & 0xFFFF;
        if (type == R_SCENE) { /* the original stays longer than the port: let go */
            ahead = 1;
            break;
        }
        if (type == R_PAD) pad[0] = r->v[0], pad[1] = r->v[1];
        else if (!first && r->read == port) compare(r, port, scene);
        take();
    }
    if (r->type == R_END) {
        screen("DONE");
        text("\n\n NO DIFFERENCES");
        ls_halt();
    }
    WORD(status, 0) = ahead ? 0 : pad[0];
    WORD(status, 4) = ahead ? 0 : pad[1];
    status[8] = status[9] = status[10] = 0; /* analog A, B; no error */
    for (int i = 1; i < 4; i++) {
        u8 *s = status + 12 * i;
        WORD(s, 0) = WORD(s, 4) = 0;
        s[8] = s[9] = 0, s[10] = 0xFF; /* no controller */
    }
    return result;
}
