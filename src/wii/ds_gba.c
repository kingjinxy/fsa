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
    u8 last[4 * 26]; /* the last record the DS was sent, as it has it */
    /* for the log: see count_record */
    u32 live, files, bytes, sent, file_at, file_bytes, file_tries;
    u64 file_start, file_sent;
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

/* For the log: how much sending only changes saves, and how long each file holds up the player's screen. */
static void count_record(Gba *g, const u8 *r, int n, int sent) {
    const int kind = r[3] >> 4;
    if (kind >= 6 && kind <= 8) {
        g->files++;
        if (kind == 6) {
            if (!g->file_sent) g->file_start = gettime(), g->file_tries = 0; /* else the game gave up waiting for it */
            g->file_tries++, g->file_at = word(r + 12), g->file_bytes = 0, g->file_sent = 0;
        }
        else g->file_bytes += n - 8;
        if (kind == 8) g->file_sent = gettime();
    } else g->live++, g->bytes += n, g->sent += sent;
    if (g->live + g->files < 300) return;
    SYS_Report("ds%d records: %u live of %u bytes, sent as %u; %u of files\n", (int)(g - gba) + 1, g->live, g->bytes,
               g->sent, g->files);
    g->live = g->files = g->bytes = g->sent = 0;
}

/* A record as OP_CHANGES in out. Returns its length, 0 if the whole record is no longer. */
static u32 changes(const Gba *g, const u8 *r, u32 words, u8 *out) {
    u32 n = 1 + (words + 7) / 8;
    out[0] = OP_CHANGES + words;
    memset(out + 1, 0, n - 1);
    for (u32 i = 0; i < words; i++) {
        if (!memcmp(r + 4 * i, g->last + 4 * i, 4)) continue;
        if (n + 4 > 4 * words) return 0;
        out[1 + i / 8] |= 1 << i % 8;
        memcpy(out + n, r + 4 * i, 4), n += 4;
    }
    return n;
}

/* Passes on the words written so far, then an op without data if there is one. */
static void pass_on(Gba *g, int op) {
    const u32 words = g->words;
    u8 *out = g->op, packed[sizeof g->op];
    u32 n = words ? 1 + 4 * words : 0;
    g->op[0] = words;
    g->words = 0;
    if (!g->booted) return;
    if (words >= RECORD_MIN) {
        u32 less = changes(g, g->op + 1, words, packed);
        if (less) out = packed, n = less;
        count_record(g, g->op + 1, 4 * words, n);
    }
    if (op >= 0) out[n++] = op;
    if (!n) return;
    if (!ds_send(g - gba, g->session, out, n)) drop(&g->joy); /* it missed some: start over */
    else if (words >= RECORD_MIN) memcpy(g->last, g->op + 1, 4 * words);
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
        if (g->ack == 2 && g->file_sent) {
            SYS_Report("ds%d file: %08x, %u bytes, %u ms to send, %u ms until it was in, tries %u\n", (int)(g - gba) + 1, g->file_at,
                       g->file_bytes, (unsigned)ticks_to_millisecs(g->file_sent - g->file_start),
                       (unsigned)ticks_to_millisecs(gettime() - g->file_start), g->file_tries);
            g->file_sent = 0;
        }
        joy_set_input(&g->joy, g->keys, g->keys >> 15 & 1, g->ack);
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
            const u8 *from = program + length - g->boot_left;
            u8 first[256];
            if (from == program) from = memcpy(first, program, n), first[0xC5] = g->port - 1; /* as GBAJoyBoot: whose GBA it is */
            if (!ds_send(i, g->session, from, n)) return 0;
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
    memset(g->last, 0, sizeof g->last); /* as the DS does */
    g->booted = 1, g->resumed_at = 0;
    return 0;
}
