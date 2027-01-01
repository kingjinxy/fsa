/* The game's side of the cable (tu_803006E8.cpp's checks) against src/wii/ds_gba.c: boot, records, the DS going
   away and coming back, another device in its port. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/wii/ds_gba.c"

static int linked, more[3], q[8], qn;
static u32 port[4] = { SI_GBA, 8, 8, 8 };
int ds_linked(int d) { return d ? more[d - 1] : linked; }
void ds_keys(int d, unsigned *k) { if (d) *k = 0x100 << d; else if (qn) { *k = q[0]; memmove(q, q + 1, sizeof q - sizeof *q); qn--; } }
/* the DS: takes the stream as ds/arm9/source/gba.c does, into a GBA program's side of its own */
u64 fake_us = 1000000;
static unsigned session[4] = { 1, 3, 5, 7 };
static Joy theirs;
static int boots, cut = -1; /* cut: bytes until the link breaks */
static u8 in[40000], image[40000];
static unsigned got;
static u32 last[26];
static unsigned at, packed; /* packed: records that came as changes */
static u8 next(void) { return in[at++]; }
static u8 player[4]; /* in the header of the program each was sent */
static void ds_takes(void) {
    for (;;) {
        unsigned need = 1;
        if (!got) return;
        if (in[0] == OP_BOOT) need = got < 5 ? 5 : 5 + (in[1] | in[2] << 8 | in[3] << 16);
        else if (in[0] != OP_READ && in[0] & OP_CHANGES) {
            unsigned n = in[0] - OP_CHANGES, set = 0;
            assert(n >= 12 && n <= 26);
            need = 1 + (n + 7) / 8;
            if (got >= need) for (unsigned i = 1; i < need; i++) set += __builtin_popcount(in[i]);
            need += 4 * set, packed++;
            assert(need < 1 + 4 * n);
        } else if (in[0] != OP_READ) assert(in[0] <= 26), need = 1 + 4 * in[0];
        if (got < need) return;
        if (in[0] == OP_BOOT) memcpy(image, in + 5, need - 5), joy_init(&theirs, (char *)image + 0xAC, 1, image + 0xC8), boots++, memset(last, 0, sizeof last);
        else if (in[0] == OP_READ) joy_read(&theirs);
        else if (!in[0]) joy_reset(&theirs);
        else {
            u32 records = theirs.records, r[26];
            at = 1;
            unsigned n = takeWords(in[0], last, r, next);
            assert(at == need);
            for (unsigned i = 0; i < n; i++) joy_write(&theirs, r[i]);
            if (n >= 12) assert(theirs.records == records + 1); /* a record is one op */
        }
        memmove(in, in + need, got -= need);
    }
}
unsigned ds_session(int d) { return session[d]; }
unsigned ds_pending(int d) { return 0; }
int ds_send(int d, unsigned s, const u8 *p, u32 n) {
    if (!ds_linked(d) || s != session[d]) return 0;
    if (n == 256 && !memcmp(p + 0xAC, "G4SE", 4)) player[d] = p[0xC5];
    if (d) return 1;
    if (cut >= 0 && (cut -= n) < 0) { cut = -1, linked = 0; return 0; }
    assert(got + n <= sizeof in);
    memcpy(in + got, p, n), got += n;
    ds_takes();
    return 1;
}
u32 SI_Probe(s32 c) { return port[c]; }
s32 __real_GBAReset(s32 c, u8 *s) { return 1; }
s32 __real_GBAGetStatus(s32 c, u8 *s) { return 1; }
s32 __real_GBARead(s32 c, u8 *d, u8 *s) { return 1; }
s32 __real_GBAWrite(s32 c, const u8 *d, u8 *s) { return 1; }
s32 __real_GBAJoyBoot(s32 c, s32 a, s32 b, u8 *p, s32 l, u8 *s) { return 99; }

static u8 program[33436], st, packet[0x20], synced[0x20];
static void is(int want) { assert(!__wrap_GBAGetStatus(1, &st) && st == want); }
static void rd(void *d) { assert(!__wrap_GBARead(1, d, &st) && (st & 0x20)); }
static void wr(const void *d) { assert(!__wrap_GBAWrite(1, d, &st)); }

static void hello(void) { /* exchangeInitialPacket, then the tick */
    u8 b[4];
    is(0x28), rd(b);
    assert(!memcmp(b, "G4SE", 4));
    is(0x20), wr("G4SE"), is(0x30), wr("\4\0\0\0");
    for (int i = 0; i < 32; i += 4) is(0x38), rd(packet + i);
    is(0x30), wr("tick"), is(0x38), rd(b);
    assert(!memcmp(b, "tick", 4));
    assert(theirs.phase == 1 && !memcmp(theirs.packet, gba[0].joy.packet, 32) && theirs.flags == 0x30);
}
/* records of every size and with any number of changes, whole at the other end */
static void varied(void) {
    static const int sizes[4] = { 26, 24, 16, 12 };
    u8 r[104] = { 0 }, k[4];
    for (int t = 0; t < 4000; t++) {
        int size = t / 7 % 4, n = sizes[size];
        for (int c = rand() % 30 * (rand() % 3); c > 0; c--) r[rand() % 104] = rand();
        r[3] = (t % 11 ? 5 : 7) << 4 | size;
        for (int i = 0; i < n; i++) is(0x30), wr(r + 4 * i);
        rd(k);
        for (int i = 0; i < n; i++) assert(joy_record(&theirs)[i] == word(r + 4 * i));
        assert(theirs.phase == 1 && !got);
    }
    assert(packed > 2000 && packed < 4000);
}
static u32 record(int kind) { /* the key word, as the game reads it */
    u8 w[4] = { 0, 0, 0, kind << 4 }, k[4];
    for (int i = 0; i < 0x1A; i++) { is(0x30), wr(w); assert((st & ~2) == 0x30); w[3] = 0; }
    rd(k);
    assert(theirs.phase == 1 && !theirs.data && !memcmp(joy_record(&theirs), joy_record(&gba[0].joy), 4 * 0x1A));
    return (u32)k[0] << 24 | k[1] << 16 | k[2] << 8 | k[3];
}
#define KEYS(w) ((w) >> 16 & 0xFF)
#define ACK(w) ((w) >> 24)

int main(void) {
    memcpy(program + 0xAC, "G4SE", 4), memcpy(program + 0xC8, "boot", 4);
    assert(SIProbe(1) == 8);
    linked = 1;
    assert(SIProbe(0) == SI_GBA && SIProbe(2) == 8 && SIProbe(1) == SI_GBA); /* the lowest empty one */
    assert(__wrap_GBAJoyBoot(0, 0, 0, program, sizeof program, &st) == 99); /* the real GBA keeps its cable */
    assert(__wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 0);
    assert(!__wrap_GBAReset(1, &st));
    hello();
    assert(packet[0] == 1 && packet[1] == 1 && packet[3] == 1 && !memcmp(packet + 4, "boot", 4));
    assert(image[0xC5] == 1); /* its port, as a cable's GBAJoyBoot puts there */
    program[0xC5] = 1;
    assert(boots == 1 && !memcmp(image, program, sizeof program));
    q[0] = 1, q[1] = 0, q[2] = 0x40, qn = 3; /* a tap and a direction: one a record */
    assert(KEYS(record(5)) == 1 && KEYS(record(5)) == 0 && KEYS(record(5)) == 0x40);
    varied();
    record(8);
    q[0] = 0x2040, q[1] = 0x2041, q[2] = 0x1041, qn = 3; /* a file is in, said once however long the DS says so */
    u32 w = record(13);
    assert(ACK(w) == 2 && KEYS(w) == 0x40);
    w = record(13);
    assert(ACK(w) == 1 && KEYS(w) == 0x41 && ACK(record(13)) == 1);
    record(10), record(12);
    q[0] = 0xB000, qn = 1; /* a message, all of it shown */
    w = record(13);
    assert(ACK(w) == 3 && (w >> 15 & 1));
    w = record(13);
    assert(ACK(w) == 1 && (w >> 15 & 1));
    q[0] = 0x5000, qn = 1; /* it dropped the link */
    u8 five[4] = { 0, 0, 0, 0x50 };
    wr(five);
    assert(!__wrap_GBAGetStatus(1, &st) && !(st & 0x30));
    joy_reset(&theirs); /* and is where the game's reset puts it */
    assert(__wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 3);
    q[0] = 0x1000, qn = 1;
    hello(), record(5);
    /* a break in the middle of a record */
    wr("\0\0\0\x50"), linked = 0;
    memcpy(synced, gba[0].joy.packet, 32);
    assert(__wrap_GBAWrite(1, (u8 *)"abcd", &st) == 1 && SIProbe(1) == 8);
    linked = 1, q[0] = 0, qn = 1; /* a rejoin lets go of the buttons */
    assert(SIProbe(1) == SI_GBA && __wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 3);
    hello();
    assert(!memcmp(packet, synced, 32) && KEYS(record(5)) == 0); /* the packet the game kept: no second upload */
    assert(boots == 1);
    /* coming back fails before any record: a full boot next */
    linked = 0, SIProbe(1), linked = 1;
    assert(__wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 3 && __wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 0);
    assert(boots == 2);
    /* the program started over on the DS: the whole of it again; the link breaks half way, and it still ends up whole */
    linked = 0, SIProbe(1), linked = 1, session[0] = 9, got = 0, cut = 20000;
    program[30000] ^= 1;
    assert(__wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 1 && SIProbe(1) == 8);
    linked = 1;
    assert(__wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 0 && boots == 4 && !got);
    assert(!memcmp(image, program, sizeof program) && !__wrap_GBAReset(1, &st));
    hello(), record(5);
    /* a GBA in its port while it was away */
    linked = 0, SIProbe(1), port[1] = SI_GBA;
    assert(__wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 99);
    linked = 1;
    assert(SIProbe(2) == SI_GBA && __wrap_GBAJoyBoot(1, 0, 0, program, sizeof program, &st) == 99);
    /* a GBA and three DSes; one leaves and comes back while the others play; then another DS takes its place */
    memset(gba, 0, sizeof gba), linked = more[0] = more[1] = 1;
    port[0] = SI_GBA, port[1] = port[2] = port[3] = 8;
    assert(SIProbe(3) == SI_GBA && SIProbe(0) == SI_GBA && __wrap_GBAJoyBoot(0, 0, 0, program, sizeof program, &st) == 99);
    for (int p = 1; p < 4; p++) assert(gba[p - 1].port == p + 1 && !__wrap_GBAJoyBoot(p, 0, 0, program, sizeof program, &st) && player[p - 1] == p && !__wrap_GBAReset(p, &st));
    linked = 0;
    assert(SIProbe(1) == 8 && SIProbe(2) == SI_GBA && SIProbe(3) == SI_GBA);
    linked = 1;
    assert(SIProbe(1) == SI_GBA && gba[0].port == 2);
    more[2] = 1; /* a fourth DS: no port left */
    assert(SIProbe(3) == SI_GBA && !gba[3].port);
    more[1] = 0;
    assert(SIProbe(3) == SI_GBA && gba[3].port == 4 && !gba[2].port && !gba[3].booted);
    puts("ds_gba: PASS");
    return 0;
}
