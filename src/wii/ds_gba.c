/* Linked DSes as GBAs. For each, the game talks to a pretend GBA here (ds/source/joy.c, the GBA program's side of
   the cable), because the radio can't answer every frame, as the cable did. All the game does to it goes on to the
   DS (ds_host.c), which runs the GBA program (ds/arm9/source/gba.c); its buttons and answers come back.
   wii_link.sh wraps the GBA library's functions; a port with a real device keeps the cable. */
#include <ogc/si.h>
#include <ogc/machine/processor.h>
#include <ogc/system.h>
#include <ogc/lwp_watchdog.h>
#include <unistd.h>
#include "../../ds/source/joy.c"
#include "wii/os_shim.h"
#include "../../ds/common/shared.h"

int ds_linked(int ds); /* ds_host.c */
void ds_keys(int ds, unsigned *keys);
unsigned ds_session(int ds), ds_pending(int ds);
int ds_send(int ds, unsigned session, const u8 *data, u32 n);

#define DS_MAX 4
typedef struct {
    Joy joy;
    int port, held; /* its port + 1, also while it is away; held while it is linked */
    int booted;
    u32 resumed_at; /* joy.records when it last came back */
    unsigned keys, ack; /* what the DS last said, ack for one key word */
    unsigned session;
    u32 boot_left;      /* bytes of a program the DS still waits for */
    u8 op[1 + 4 * 26 + 1], words; /* written and not sent on yet; room for one more op */
} Gba;
static Gba gba[DS_MAX];

static Gba *owner(int port) {
    for (int i = 0; i < DS_MAX; i++)
        if (gba[i].port == port + 1) return &gba[i];
    return NULL;
}

/* Gives a linked DS the port it had, else the lowest empty one, else that of a DS that is away. Nothing
   yet if a port hasn't answered. Returns 1 when it got one. */
static int plug_in(int i) {
    Gba *g = &gba[i];
    if (!ds_linked(i)) g->held = 0;
    if (!ds_linked(i) || g->held) return 0;
    u32 own = g->port ? SI_Probe(g->port - 1) : 0;
    if (own == SI_ERROR_BUSY) return 0;
    if (own != SI_ERROR_NO_RESPONSE) {
        int to = -1;
        for (int p = 0; p < 4; p++) {
            u32 type = SI_Probe(p);
            if (type == SI_ERROR_BUSY) return 0;
            if (type != SI_ERROR_NO_RESPONSE) continue;
            Gba *had = owner(p);
            if (!had) { to = p; break; }
            if (to < 0 && had != g && !ds_linked(had - gba)) to = p;
        }
        if (to < 0) return 0;
        if (owner(to)) owner(to)->port = 0;
        g->port = to + 1;
        g->booted = 0;
    }
    if (g->session != ds_session(i)) g->session = ds_session(i), g->booted = g->boot_left = 0;
    g->words = 0;
    if (!g->booted) joy_init(&g->joy, "G4SE", g->port - 1, (const u8[4]){0}); /* no answers before the game boots it */
    return g->held = 1;
}

/* The DS in this port, or NULL. The game asks from a thread per port. */
static Gba *ds_at(int chan) {
    u32 level, got = 0;
    _CPU_ISR_Disable(level);
    for (int i = 0; i < DS_MAX; i++) got |= plug_in(i) << i;
    Gba *g = owner(chan);
    if (g && !g->held) g = NULL;
    _CPU_ISR_Restore(level);
    for (int i = 0; i < DS_MAX; i++)
        if (got >> i & 1) SYS_Report("ds%d: player %d\n", i + 1, gba[i].port);
    return g;
}

/* Passes on the words written so far, then an op without data if there is one. */
static void pass_on(Gba *g, int op) {
    u32 n = g->words ? 1 + 4 * g->words : 0;
    g->op[0] = g->words;
    g->words = 0;
    if (op >= 0) g->op[n++] = op;
    if (g->booted && n && !ds_send(g - gba, g->session, g->op, n)) drop(&g->joy); /* it missed some: start over */
}

/* The game's name for it; libogc's own callers keep SI_Probe. */
u32 SIProbe(s32 chan) { return ds_at(chan) ? SI_GBA : SI_Probe(chan); }

s32 __real_GBAReset(s32 chan, u8 *status);
s32 __wrap_GBAReset(s32 chan, u8 *status) {
    Gba *g = ds_at(chan);
    if (!g) return __real_GBAReset(chan, status);
    joy_reset(&g->joy);
    pass_on(g, 0);
    *status = joy_status(&g->joy);
    return 0;
}

s32 __real_GBAGetStatus(s32 chan, u8 *status);
s32 __wrap_GBAGetStatus(s32 chan, u8 *status) {
    Gba *g = ds_at(chan);
    if (!g) return __real_GBAGetStatus(chan, status);
    *status = joy_status(&g->joy);
    return 0;
}

/* A transfer returns the status from before the GBA reacts to it. */
s32 __real_GBARead(s32 chan, u8 *data, u8 *status);
s32 __wrap_GBARead(s32 chan, u8 *data, u8 *status) {
    Gba *g = ds_at(chan);
    if (!g) return __real_GBARead(chan, data, status);
    *status = joy_status(&g->joy);
    store(data, joy_read(&g->joy));
    pass_on(g, OP_READ);
    return 0;
}

/* Temporary: why a DS's player can't talk (docs/walkthrough.md, 2026-12-31). What the game tests, at each press of A;
   offsets from include/game/Player.h, Message.h and tu_80301CD0.cpp. */
#ifndef DS_TEST
extern u8 *gPlayerManager_8053AC90, *lbl_8053AD78;
extern u8 lbl_8053ACD4[4], lbl_8053AD20[4], lbl_8053AD24[4], lbl_8053AD04[4], lbl_804FBC18[4][32][0x11C];
extern s32 lbl_80504A18[4], lbl_80504A28[4];
static void talk_log(int p, unsigned keys) {
    if (!gPlayerManager_8053AC90 || !lbl_8053AD78) return;
    const u8 *m = ((u8 **)(gPlayerManager_8053AC90 + 4))[p], *w = ((u8 **)(lbl_8053AD78 + 0x114))[p];
    if (!m || !w) return;
    const u8 *q = lbl_804FBC18[p][lbl_80504A18[p]];
#define W(o) (*(const s32 *)(m + (o)))
    SYS_Report("talk p%d: keys %04x, window %u opt %04x, files %d-%d last %u, message %u %u %u\n", p + 1, keys, w[0x24],
               *(const u16 *)(w + 0x28), lbl_80504A18[p], lbl_80504A28[p], lbl_8053ACD4[p], lbl_8053AD20[p], lbl_8053AD24[p],
               lbl_8053AD04[p]);
    SYS_Report("talk p%d: file \"%.40s\" at %08x used %u words %d of %d wait %d for layer %d\n", p + 1, q, *(const u32 *)(q + 0x114),
               q[0x118], *(const s32 *)(q + 0x104), *(const s32 *)(q + 0x100), *(const s32 *)(q + 0x10C), *(const s32 *)(q + 0x110));
    SYS_Report("talk p%d: layer %d state %x leader %d target %d/%d %u%u%u hold %d busy %u%u%u%u lock %d pad %u\n", p + 1, W(0x3B4),
               W(0x1240), W(0xD60), W(0xD3C), W(0xD44), m[0xD4C], m[0xD4D], m[0xD4E], W(0xD50), m[0x454], m[0x456], m[0xCE8],
               m[0x1216], W(0x11F0), m[0x11EA]);
#undef W
}
/* Each frame: whom player p is talking to, and every window's state, when that changes. */
static void talk_watch(int p) {
    static u32 was[4];
    if (!gPlayerManager_8053AC90 || !lbl_8053AD78) return;
    const u8 *m = ((u8 **)(gPlayerManager_8053AC90 + 4))[p], *const *w = (const u8 *const *)(lbl_8053AD78 + 0x114);
    if (!m || !w[0] || !w[1] || !w[2] || !w[3]) return;
    s32 target = *(const s32 *)(m + 0xD44);
    u32 now = target << 8 | m[0xD4C] << 5 | m[0xD4D] << 4 | w[p][0x24];
    if (now == was[p]) return;
    was[p] = now;
    SYS_Report("talk p%d now: target %d %u%u, windows %u %u %u %u, opts %04x %04x\n", p + 1, target, m[0xD4C], m[0xD4D], w[0][0x24],
               w[1][0x24], w[2][0x24], w[3][0x24], *(const u16 *)(w[0] + 0x28), *(const u16 *)(w[1] + 0x28));
}
#else
#define talk_log(p, keys)
#define talk_watch(p)
#endif

s32 __real_GBAWrite(s32 chan, const u8 *data, u8 *status);
s32 __wrap_GBAWrite(s32 chan, const u8 *data, u8 *status) {
    Gba *g = ds_at(chan);
    if (!g) return __real_GBAWrite(chan, data, status);
    u32 w = word(data);
    if (g->joy.phase == 1 && g->joy.data == 0 && w >> 28 >= 5) { /* a record starts: one a frame, so one change a frame */
        pass_on(g, -1);
        unsigned was = g->keys;
        ds_keys(g - gba, &g->keys);
        unsigned ack = g->keys >> 12 & 3;
        g->ack = ack >= 2 && ack != (was >> 12 & 3) ? ack : 1; /* a GBA says each once */
        joy_set_input(&g->joy, g->keys, g->keys >> 15 & 1, g->ack);
        talk_watch(chan);
        if (g->keys & ~was & 1) talk_log(chan, g->keys);
        if (g->keys & ~was & 1 << 14) drop(&g->joy); /* the GBA program dropped the link */
    }
    *status = joy_status(&g->joy);
    joy_write(&g->joy, w);
    if (g->words == 26) pass_on(g, -1);
    memcpy(g->op + 1 + 4 * g->words++, data, 4);
    return 0;
}

/* The whole program, as a cable would carry it. 0 if the DS went away; what it lacks then goes first next time. */
static int boot(Gba *g, const u8 *program, u32 length) {
    const int i = g - gba;
    const u8 head[5] = { OP_BOOT, length, length >> 8, length >> 16, length >> 24 };
    for (int again = g->boot_left != 0; again >= 0; again--) {
        if (!g->boot_left) {
            if (!ds_send(i, g->session, head, sizeof head)) return 0;
            g->boot_left = length;
        }
        while (g->boot_left) {
            u32 n = g->boot_left < 256 ? g->boot_left : 256;
            if (!ds_send(i, g->session, program + length - g->boot_left, n)) return 0;
            g->boot_left -= n;
        }
    }
    for (u64 start = gettime(); ds_pending(i); usleep(1000))
        if (!ds_linked(i) || ds_session(i) != g->session || ticks_to_millisecs(gettime() - start) > 5000) return 0;
    return 1;
}

s32 __real_GBAJoyBoot(s32 chan, s32 color, s32 speed, u8 *program, s32 length, u8 *status);
s32 __wrap_GBAJoyBoot(s32 chan, s32 color, s32 speed, u8 *program, s32 length, u8 *status) {
    Gba *g = ds_at(chan);
    if (!g) return __real_GBAJoyBoot(chan, color, speed, program, length, status);
    *status = 0;
    if (g->booted && g->joy.records != g->resumed_at) { /* back after a break: a GBA still running its program says so */
        g->resumed_at = g->joy.records;
        joy_reset(&g->joy);
        pass_on(g, 0);
        return 3; /* GBA_JOYBOOT_UNKNOWN_STATE */
    }
    u64 start = gettime();
    g->booted = g->words = 0;
    if (!boot(g, program, length)) return 1; /* GBA_NOT_READY */
    SYS_Report("ds%d: has the GBA program after %u ms\n", (int)(g - gba) + 1, (unsigned)ticks_to_millisecs(gettime() - start));
    unsigned old = ~0u; /* what it said before that is over; its buttons aren't */
    while (old != g->keys) old = g->keys, ds_keys(g - gba, &g->keys);
    joy_init(&g->joy, (const char *)program + 0xAC, chan, program + 0xC8);
    g->booted = 1, g->resumed_at = 0;
    return 0;
}
