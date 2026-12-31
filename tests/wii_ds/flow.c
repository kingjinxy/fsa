/* src/wii/ds_host.c's sending loop against several DSes on one radio. Each hears every command and takes only
   its own, as the Download Station client does (read from its code): a repeat or a packet just behind the last is
   dropped by number, the menu's packets add up, the program's are filed by number, and the empty packet needs
   every byte. A linked one presses buttons all the while. The radio loses commands in bursts and, as on the Wii,
   does not say so. */
#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include "../../src/wii/ds_host.c"

u64 fake_us = 1000000;
void shim_active(void) {}
s32 IOS_Ioctlv(s32 fd, s32 c, s32 in, s32 io, ioctlv *v) { (void)fd; (void)c; (void)in; (void)io; (void)v; return 0; }

static u8 m[228], prog[116698];
typedef struct { /* a DS */
    Ds *d;
    u8 file[sizeof prog], have[4096];
    u32 last[8], got_len;
    int ended, lost, loss; /* ended: 1 whole, -1 bytes missing */
    Events e;              /* linked: its buttons */
    u32 frame, polled;
    u64 heard, gap;
    u16 pressed[4096];
    u32 presses, taken;
    u16 session;           /* and what the game does to its GBA */
    u32 in, put, checked;
    u8 ring[0x10000];
} Sim;
static Sim sims[4];
/* answers come after the send has returned, as the Wii's log showed */
static u8 queue[8][0x200], *answer;
static int queued, lens[8], answers_len;

/* a record of the answer, as the radio's log showed it: length, signal, channel, 0, data */
static void reply(Sim *s, const void *data, int n, int size) {
    u8 *r = answer + 10 + answers_len;
    memset(r, 0, size);
    r[1] = n, r[3] = 0xB6, r[5] = s->d->chan;
    memcpy(r + 8, data, n);
    answers_len += size;
    answer[5]++, answer[7] = size;
}
static void say(Sim *s, int port, int kind, int part, const char *text) {
    u8 b[10] = { 4, port, kind, part };
    if (text) memcpy(b + 2, text, strlen(text));
    reply(s, b, 10, 22);
}

static int fresh(Sim *s, int port, u32 number) { /* the wireless library's filter */
    u32 now = (number << 1) & 0xFFFF, was = s->last[port & 7];
    if (!(was & 1) && ((was - now) & 0xFFFF) < 0x100) return 0;
    s->last[port & 7] = now;
    return 1;
}

static void take(Sim *s, const u8 *c) { /* a menu or program packet */
    u32 port = c[0] & 15, n = 2 * c[1] - 2, pos = c[2] | c[3] << 8;
    if (port < 14 || (c[6 + n] | c[7 + n] << 8) != 1 << s->d->chan) return; /* another's */
    if (!fresh(s, port, c[4 + n] | c[5 + n] << 8) || s->ended || pos == 0xFFFE) return;
    if (pos == 0xFFFF) { s->ended = s->got_len == (port == 15 ? sizeof prog : sizeof m) ? 1 : -1; return; }
    if (port == 15 && s->have[pos]++) return;
    memcpy(s->file + pos * (port == 15 ? 0x7E : 0x1E), c + 4, n);
    s->got_len += n;
}

/* as ds/arm7/source/main.c takes it: bytes in order, each once; here they count up */
static u8 stream_byte(u32 at) { return at * 7 + (at >> 8); }
static void take_stream(Sim *s, const u8 *p, int len) {
    for (int n; len >= 6 && p[0]; p += n, len -= n) {
        n = 6 + ((p[1] + 1) & ~1);
        assert(n <= len);
        if (p[0] != s->d->chan || p[4] != (u8)s->session) continue;
        u32 have = (u16)(s->in - (p[2] | p[3] << 8)), count = p[1];
        for (; have < count; have++, s->in++) assert(p[6 + have] == stream_byte(s->in));
    }
    assert(len >= 2 && !p[0]); /* ends with a 0 */
}

static int cmd_len;
static void hears(Sim *s, const u8 *c, int polled) {
    int state = s->d->state;
    /* the program's own part of the exchange is the one under test: the menu gets a fair radio */
    if (rand() % 12 == 0) s->lost = rand() % 100 < (state == SENDFILE || state == LINK ? s->loss : 5);
    if (s->lost) return;
    if (state == MENUDATA || state == SENDFILE) {
        take(s, c);
        if (state == MENUDATA && s->ended) {
            assert(s->ended == 1 && !memcmp(s->file, m, sizeof m));
            s->got_len = s->ended = 0;
        }
    }
    if (state == LINK) {
        if (memcmp(c + 1, "\1FSAW", 5) || c[10] != 'B') return;
        evAck(&s->e, c[10 + s->d->chan]);
        if (fake_us - s->heard > s->gap) s->gap = fake_us - s->heard;
        s->heard = fake_us;
        take_stream(s, c + 26, cmd_len - 26);
    }
    if (!polled || rand() % 10 == 0) return; /* or heard, nothing to say */
    if (state == LINK) {
        u8 b[30] = { 14, 0x81, 'F', 'P', c[6], c[7] };
        evPack(&s->e, s->frame, b + 6);
        put_le16(b + 26, s->in), put_le16(b + 28, s->session);
        reply(s, b, 30, 46);
    } else if (state == GETNAME) {
        if (c[0] == 0x11 && c[2] == 1) {
            u8 b[10] = { 4, 1, 7, s->polled++ % 5, ' ', 0, ' ', 0, ' ' };
            reply(s, b, 10, 22);
        }
    } else if (state == MENUWAIT) say(s, 0xD, 0, 0, "demomenu");
    else if (state == MENUWAITLEN) say(s, 0xE, 0, 0, NULL);
    else if (state == WAITSELECT) say(s, 0xD, 0, 0, "file.nds");
    else if (state == DATAWAITLEN) say(s, 0xF, 0, 0, NULL);
    else say(s, 1, 8, 0, NULL);
}

s32 IOS_IoctlvFormat(s32 h, s32 fd, s32 ioctl, const char *format, ...) {
    (void)h; (void)fd;
    if (ioctl != 0x1008) return 0;
    va_list ap;
    va_start(ap, format);
    const u8 *p = va_arg(ap, const u8 *);
    int to = p[0x208] << 8 | p[0x209];
    assert(queued < 8);
    answer = queue[queued], answers_len = 0;
    memset(answer, 0, sizeof queue[0]);
    int len = va_arg(ap, int);
    va_end(ap);
    cmd_len = len;
    assert(len <= 0x1F0);
    /* our own command says how many halfwords lie between its first two bytes and the last two */
    assert(memcmp(p + 2, "FSAW", 4) || len == 2 * p[0] + 4);
    assert(to && !(to & 1));
    fake_us += 600;
    for (int i = 0; i < 4; i++)
        if (sims[i].d && sims[i].d->chan) hears(&sims[i], p, to >> sims[i].d->chan & 1);
    lens[queued++] = 10 + answers_len;
    return 0;
}

static Sim *join(int i, int channel) {
    u8 mac[6] = { 0, 9, 0xBF, 0, 0, i };
    Sim *s = &sims[i];
    joined(channel, mac);
    s->d = on_channel(channel);
    s->heard = fake_us;
    for (int k = 0; k < 8; k++) s->last[k] = 1;
    return s;
}

static u32 slowest, buttons, streamed;
static u64 worst_gap;

/* downloads DSes at once while `players` more play. loss: percent of commands lost, in bursts of about 12 */
static int run(int downloads, int players, int loss, unsigned seed) {
    static u8 a[0x220], b[0x220];
    srand(seed);
    memset(sims, 0, sizeof sims), memset(ds, 0, sizeof ds), memset(a, 0, sizeof a), memset(b, 0, sizeof b);
    for (u32 i = 0; i < sizeof m; i++) menu[i] = m[i] = rand();
    for (u32 i = 0; i < sizeof prog; i++) prog[i] = rand();
    memcpy(prog + 0x7E, "\15\1FSAW", 6); /* our program is in it, and other DSes hear that */
    cmd = a, link_cmd = b, menu_len = sizeof m, haxx = prog, haxx_len = sizeof prog;
    for (int i = 0; i < downloads + players; i++) {
        Sim *s = join(i, 4 - i); /* any channel */
        s->loss = loss;
        s->session = 0x1235 + 2 * i, s->in = s->put = rand() % 200000; /* any program, anywhere in it */
        if (i >= downloads) go(s->d, LINK);
    }
    u64 from = fake_us, frame = fake_us;
    int busy = 1;
    while (busy && fake_us - from < 400000000) {
        u32 wait = turn();
        for (int i = 0; i < queued; i++) received(queue[i], lens[i]);
        queued = 0;
        fake_us += wait + 100; /* and the wakeup */
        while (fake_us - frame >= 16667) { /* the DSes' and the game's frame */
            frame += 16667;
            for (int i = downloads; i < downloads + players; i++) {
                Sim *s = &sims[i];
                s->frame++;
                if (rand() % 8 == 0 && (u8)(s->e.made - s->e.acked) < EVQ && s->presses < 4096) {
                    u16 keys = s->e.last ^ 1 << rand() % 10;
                    s->pressed[s->presses++] = keys;
                    evSample(&s->e, keys, s->frame);
                }
                /* the game's record and more, as it would while it loads; not before the first reply */
                if (s->d->session == s->session && ds_linked(s->d - ds) && ds_pending(s->d - ds) < 3000) {
                    u8 op[105];
                    for (int k = 0; k < 105; k++) op[k] = stream_byte(s->put + k);
                    assert(ds_send(s->d - ds, s->session, op, sizeof op));
                    s->put += sizeof op;
                    streamed += sizeof op;
                }
                unsigned now = ~0u;
                ds_keys(s->d - ds, &now);
                if (now != ~0u && s->taken++) /* the first lets go of everything */
                    assert(s->taken - 2 < s->presses && now == s->pressed[s->taken - 2]);
            }
        }
        busy = 0;
        for (int i = 0; i < downloads; i++) busy |= sims[i].d->state != POST && sims[i].ended >= 0;
    }
    for (int i = 0; i < downloads; i++)
        if (sims[i].ended != 1 || memcmp(sims[i].file, prog, sizeof prog)) return 0;
    if (fake_us - from > slowest) slowest = fake_us - from;
    for (int i = downloads; i < downloads + players; i++) {
        assert(sims[i].presses < 100 || sims[i].taken + 100 > sims[i].presses);
        assert(ds_linked(sims[i].d - ds));
        assert(sims[i].put - sims[i].in <= 4096 && sims[i].in > 0);
        buttons += sims[i].taken;
        if (sims[i].gap > worst_gap) worst_gap = sims[i].gap;
    }
    return 1;
}

int main(int argc, char **argv) {
    int downloads = atoi(argv[1]), players = atoi(argv[2]), tries = atoi(argv[3]);
    for (int loss = 0; loss <= 80; loss += 20) {
        int ok = 0;
        slowest = buttons = streamed = worst_gap = 0;
        for (int seed = 1; seed <= tries; seed++) ok += run(downloads, players, loss, seed);
        printf("%d downloading, %d playing, %d %% lost: %d of %d, slowest %u s; %u button changes and %u KB in order, longest silence %u ms\n",
               downloads, players, loss, ok, tries, slowest / 1000000, buttons, streamed / 1024, (unsigned)(worst_gap / 1000));
        assert(ok * 25 >= tries * 24);
    }
    /* places: the same DS gets its own back, on another channel too; a new one that of the longest gone */
    memset(ds, 0, sizeof ds);
    for (int i = 0; i < 4; i++) fake_us += 10, join(i, i + 1);
    Ds *second = on_channel(2), *third = on_channel(3);
    second->chan = third->chan = 0, second->state = third->state = NONE;
    assert(join(2, 7)->d == third && join(1, 3)->d == second);
    second->chan = 0;
    joined(2, (const u8 *)"other!");
    assert(on_channel(2) == second);
    printf("PASS %d+%d\n", downloads, players);
    return 0;
}
