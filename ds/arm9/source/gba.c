// Runs the GBA program the game sends its GBAs, as the Wii passes it on. Nothing of it is in this program.
//
// The DS has most of a GBA's memory at the same addresses. What differs is changed in the program once it is in:
// - hardware registers: it writes them to s_io, and gbaVBlank does what they ask for;
// - sprite tiles are elsewhere (0x06400000);
// - the BIOS calls it makes are functions here;
// - where it waits for the next record, it calls gbaWait, which hands it what the Wii did to its JOY port.
// Our own code is linked behind the GBA's 256 KB of RAM, and the ARM7's is kept out of the shared 32 KB that
// serve as its fast RAM (see the Makefiles).
#include <calico.h>
#include <nds.h>
#include <string.h>
#include "gba.h"

#define PROGRAM 0x02025800 // the program once unpacked (USA, G4SE01), its code's end, its data
#define CODE_END 0x0202F098
#define SIZE 44440
#define ENTRY 0x02025A0D
#define ISR_JOY 0x02025CFD
#define ISR_VBLANK 0x02027AA5
#define WAIT 0x02026D14 // the test and the call in its waiting loop
#define BIOS 0x0202F068 // its four BIOS calls, then a reset function
#define JOY ((volatile u8*)0x03005A40) // its link state; 0: phase, 2: frames since the game was last heard
#define KEY_WORD (*(volatile u32*)0x03004D00) // what the game reads after each record
#define GOT_RECORD (*(volatile u8*)0x03002F20)
#define STACK 0x03007E00

static u16 s_io[0x200] __attribute__((aligned(4))); // the GBA's 0x04000000-0x040003FF
#define IO(reg) s_io[(reg) / 2]
#define IO32(reg) (IO(reg) | (u32)IO((reg) + 2) << 16)
static u32 s_none[2]; // instead of a cartridge
static volatile bool s_running;
static u32 s_last[26]; // the last record, which the next may say only the changes to
static volatile Shared* s_sh;
volatile GbaState gbaState;

// ---- BIOS

void biosCopy(const void* src, void* dst, u32 how) {
    u32 n = how & 0x1FFFFF, fixed = how >> 24 & 1;
    if (how >> 26 & 1) {
        const u32* s = (const u32*)((u32)src & ~3);
        volatile u32* d = (volatile u32*)((u32)dst & ~3);
        for (; n; n--, s += !fixed) *d++ = *s;
    } else {
        const u16* s = (const u16*)((u32)src & ~1);
        volatile u16* d = (volatile u16*)((u32)dst & ~1);
        for (; n; n--, s += !fixed) *d++ = *s;
    }
}

void biosFastCopy(const void* src, void* dst, u32 how) {
    u32 fixed = how & 1 << 24;
    how = ((how & 0x1FFFFF) + 7) & ~7;
    if ((u32)dst != 0x07000000) { biosCopy(src, dst, how | fixed | 1 << 26); return; }
    const u16* s = src; // the sprites, moved to where the picture is
    volatile u16* d = dst;
    for (u32 i = 0; i < how * 2; i += 4, s += 4, d += 4) {
        d[0] = (s[0] & 0xFF00) | ((s[0] + GBA_Y) & 0xFF);
        d[1] = (s[1] & 0xFE00) | ((s[1] + GBA_X) & 0x1FF);
        d[2] = s[2], d[3] = s[3];
    }
}

// LZ77 to 16-bit memory. Returns the length.
u32 biosUnpack(const u8* src, u16* dst) {
    u32 size = src[1] | src[2] << 8 | src[3] << 16, at = 0, half = 0;
    src += 4;
    #define PUT(b) do { u32 v = (b); if (at & 1) dst[at / 2] = half | v << 8; else half = v; at++; } while (0)
    while (at < size) {
        u32 flags = *src++;
        for (int i = 0; i < 8 && at < size; i++, flags <<= 1) {
            if (!(flags & 0x80)) { PUT(*src++); continue; }
            u32 n = (src[0] >> 4) + 3, back = ((src[0] & 15) << 8 | src[1]) + 1;
            src += 2;
            for (; n && at < size; n--) {
                u32 from = at - back;
                PUT(from == (at & ~1) && (at & 1) ? half : dst[from / 2] >> (from & 1 ? 8 : 0) & 0xFF);
            }
        }
    }
    if (at & 1) dst[at / 2] = half;
    return size;
}

// ---- what the game does to its GBA

static u8 next(void) {
    u32 out = s_sh->out;
    while (s_sh->in == out) threadSleep(500);
    u8 b = s_sh->ring[out % RING];
    s_sh->out = out + 1;
    return b;
}
static u32 nextWord(void) {
    u32 w = 0;
    for (int i = 0; i < 32; i += 8) w |= (u32)next() << i;
    return w;
}

static void joy(unsigned what) {
    IO(0x140) = what;
    ((void (*)(void))ISR_JOY)();
}

// What the Wii has to know: bits 12-13 what the program says in its key word (1 nothing, 2 a file is in, 3 a
// message is in), 14 that it dropped the link, 15 that its text has been shown. The ARM7 adds the buttons.
static void answer(unsigned a) {
    static unsigned last = 1 << 12;
    if (a == last) return;
    s_sh->answers[s_sh->answers_in % ANSWERS] = last = a;
    s_sh->answers_in++;
}

static void load(void);
static void caches(bool on);

void gbaWait(void) {
    static bool up;
    if (!s_running) caches(true), up = false, s_running = true;
    u32 w = KEY_WORD;
    if (JOY[0]) up = true;
    answer((w & 3) << 12 | (up && !JOY[0]) << 14 | (w >> 23 & 1) << 15);
    if (up && !JOY[0]) up = false, gbaState.drops++;
    while (!GOT_RECORD) {
        unsigned op = next();
        if (op == OP_BOOT) load(); // doesn't return
        else if (op == OP_READ) joy(4);
        else if (!op) up = false, joy(1);
        else {
            u32 r[26];
            op = takeWords(op, s_last, r, next);
            // A file for the sprite tiles: they are elsewhere. The first byte is the sum of those from the ninth.
            if (r[0] >> 28 == 6 && op >= 12 && r[3] >> 16 == 0x0601) r[3] += 0x3F0000, r[0] = (r[0] & ~0xFF) | ((r[0] + 0x3F) & 0xFF);
            for (unsigned i = 0; i < op; i++) {
                IO(0x150) = r[i], IO(0x152) = r[i] >> 16;
                joy(2);
            }
            if (GOT_RECORD) gbaState.records++;
        }
        if (JOY[0]) up = true;
        else if (up) answer(1 << 14 | 1 << 12), up = false, gbaState.drops++;
    }
}

// ---- loading

static void call(u32 at, void* to) { // a Thumb call (BLX) to an ARM function; at is 4-byte aligned
    s32 d = (u32)to - (at + 4);
    ((u16*)at)[0] = 0xF000 | (d >> 12 & 0x7FF);
    ((u16*)at)[1] = 0xE800 | (d >> 1 & 0x7FE);
}

static bool patch(void) {
    if (*(u16*)WAIT != 0x2801 || *(u16*)(WAIT + 2) != 0xD101 || *(u16*)BIOS != 0xDF0C || *(u16*)(BIOS + 16) != 0x4B05) return false;
    // Every constant its code loads: registers, sprite tiles, the cartridge.
    for (u32 at = PROGRAM + 0x20C; at < CODE_END; at += 2) {
        u16 op = *(u16*)at;
        if (op >> 11 != 9) continue;
        u32* c = (u32*)(((at + 4) & ~3) + (op & 0xFF) * 4);
        if ((u32)c >= PROGRAM + SIZE) continue;
        u32 v = *c;
        if (v >> 10 == 0x04000000 >> 10 && v != 0x04000130 && v != 0x040000D4 && v != 0x04000208) *c = (u32)s_io + (v & 0x3FF);
        else if (v >= 0x06010000 && v < 0x06018000) *c = v + 0x3F0000;
        else if (v >> 8 == 0x080000) *c = (u32)s_none;
    }
    *(u16*)(WAIT + 2) = 0x46C0; // call it whatever the test says
    call(WAIT + 4, gbaWait);
    // CpuFastSet, CpuSet, LZ77UnCompVram; RegisterRamReset and the reset function do nothing
    void* const to[3] = { biosFastCopy, biosCopy, biosUnpack };
    for (int i = 0; i < 3; i++) {
        u32 stub = BIOS + 20 + 8 * i;
        *(u16*)(BIOS + 4 * i) = 0xE000 | ((stub - (BIOS + 4 * i + 4)) >> 1 & 0x7FF);
        ((u16*)stub)[0] = 0x4B00, ((u16*)stub)[1] = 0x4718; // ldr r3, [pc]; bx r3
        *(u32*)(stub + 4) = (u32)to[i];
    }
    *(u16*)(BIOS + 12) = *(u16*)(BIOS + 16) = 0x4770;
    return true;
}

// Off, the processor stops while DMA runs, as a GBA does; the program's start relies on that.
static void caches(bool on) {
    ArmIrqState irq = armIrqLockByPsr();
    armDCacheFlushAll();
    armICacheInvalidateAll();
    u32 c;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(c));
    c = on ? c | 0x1004 : c & ~0x1004;
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0" :: "r"(c));
    armIrqUnlockByPsr(irq);
}

static void load(void) {
    s_running = false;
    u32 len = nextWord();
    u8* image = (u8*)0x02000000;
    for (u32 i = 0; i < len; i++) { u8 b = next(); if (i < 0x20000) image[i] = b; }
    gbaState.boots++;
    memset(s_last, 0, sizeof s_last);
    memset(s_io, 0, sizeof s_io);
    image[0xC4] = 1; // what a GBA's BIOS leaves there: started through the JOY port
    if (biosUnpack(image + 0x268, (u16*)PROGRAM) != SIZE || !patch()) {
        gbaState.unknown = 1;
        for (;;) threadSleep(100000);
    }
    memset((void*)0x03000000, 0, 0x7000);
    caches(false);
    __asm__ volatile("mov sp, %0\n\tbx %1" :: "r"(STACK), "r"(ENTRY));
    __builtin_unreachable();
}

static int run(void* arg) {
    (void)arg;
    while (next() != OP_BOOT) {} // the Wii sends nothing else first
    load();
    return 0;
}

// ---- the screen

// A scroll register that changes from line to line: the GBA program has DMA copy its table, a value a line. Ours
// starts further down and has the picture's position in it.
static void lineScroll(unsigned ch, unsigned from) {
    static u16 table[2][192] __attribute__((aligned(32)));
    REG_DMAxCNT_H(ch) = 0;
    u32 cnt = IO32(from + 8), reg = IO32(from + 4) - (u32)s_io;
    if (cnt >> 28 != 0xA || reg >= 0x20) return;
    const u16* values = (const u16*)IO32(from);
    u16* t = table[ch];
    for (int i = 0; i < 192; i++) { // after line i, for line i + 1
        int line = i + 1 - GBA_Y;
        t[i] = (line <= 0 || line >= 160 ? IO(reg) : values[line - 1]) - GBA_X;
    }
    armDCacheFlush(t, sizeof table[0]);
    REG_DMAxSAD(ch) = (u32)t;
    REG_DMAxDAD(ch) = 0x04000000 + reg;
    REG_DMAxCNT(ch) = 0x9240U << 16 | 1; // on, each line's end, repeat, same register, next value
}

// The GBA's window in ours: 0 if there is none.
static u16 span(u16 gba, unsigned size, unsigned at) {
    unsigned from = gba >> 8, to = gba & 0xFF;
    if (to > size || from > to) to = size;
    return from >= to ? 0 : (from + at) << 8 | (to + at);
}

static void showRegisters(void) {
    for (int r = 0x08; r < 0x10; r += 2) *(vu16*)(0x04000000 + r) = IO(r);
    for (int r = 0x10; r < 0x20; r += 4) {
        *(vu16*)(0x04000000 + r) = IO(r) - GBA_X;
        *(vu16*)(0x04000002 + r) = IO(r + 2) - GBA_Y;
    }
    *(vu16*)0x0400004C = IO(0x4C);
    for (int r = 0x50; r < 0x56; r += 2) *(vu16*)(0x04000000 + r) = IO(r);
    // Window 1 is the GBA's screen, with nothing around it; window 0 is the GBA program's own.
    u16 d = IO(0), h = span(IO(0x40), 240, GBA_X), v = span(IO(0x44), 160, GBA_Y);
    bool own = d & 0x2000;
    *(vu16*)0x04000040 = h, *(vu16*)0x04000044 = v;
    *(vu16*)0x04000042 = GBA_X << 8 | (GBA_X + 240), *(vu16*)0x04000046 = GBA_Y << 8 | (GBA_Y + 160);
    *(vu16*)0x04000048 = (IO(0x48) & 0x3F) | (own ? IO(0x4A) & 0x3F : 0x3F) << 8;
    *(vu16*)0x0400004A = 0;
    *(vu32*)0x04000000 = 1 << 16 | 0x4000 | (own && h && v ? 0x2000 : 0) | (d & 0x9F87) | (d & 0x40) >> 2 | (u32)(d & 0x20) << 18;
    lineScroll(0, 0xB0);
    lineScroll(1, 0xD4);
}

void gbaVBlank(void) {
    if (!s_running) return;
    JOY[2] = 0; // the radio has gaps the cable hasn't: no giving up. A real loss starts over from the Wii
    ((void (*)(void))ISR_VBLANK)();
    showRegisters();
    for (int i = 0; i < 0x20; i++) s_sh->sound[i] = IO(0x60 + 2 * i);
    s_sh->sounds++;
    for (int r = 0x64; r <= 0x7C; r += 8) IO(r) &= 0x7FFF; // the start bit reads as 0
}

void gbaStart(volatile Shared* sh) {
    s_sh = sh;
    // Two more memory regions: the shared RAM the program works in, and main RAM's second image, uncached, for
    // what the ARM7 also uses.
    *(vu8*)0x04000247 = 0; // all of the shared RAM to this processor
    u32 perm;
    __asm__ volatile("mcr p15, 0, %0, c6, c2, 0" :: "r"(0x0300001D)); // 32 KB
    __asm__ volatile("mcr p15, 0, %0, c6, c3, 0" :: "r"(0x0240002B)); // 4 MB
    __asm__ volatile("mrc p15, 0, %0, c5, c0, 2" : "=r"(perm));
    __asm__ volatile("mcr p15, 0, %0, c5, c0, 2" :: "r"((perm & ~0xFF00) | 0x3300));
    static Thread thread;
    threadPrepare(&thread, run, NULL, (void*)STACK, MAIN_THREAD_PRIO + 8);
    threadStart(&thread);
}
