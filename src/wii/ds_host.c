/* The Wii as a DS's host, in two phases on one radio. First Download Play: the DS gets the user's
   own Download Station client (signed, so a stock DS takes it), which fetches our program wrapped by
   HaxxStation. Then the link: our program joins the same network, sends its buttons and gets
   what the game does to its GBA (a stream of bytes, see ds/common/shared.h).
   Up to four DSes, each at its own point; the linked ones share one command. The game takes the
   buttons through ds_gba.c.

   Download Play is ported from FIX94/wii-ds-rom-sender source/main.c (MIT, Copyright (C) 2017 FIX94;
   tests/ds_wireless/wii/LICENSE.wii-ds-rom-sender), with its timings; the link is the one
   tests/ds_wireless/wii runs.

   On when sd:/fsa/ds/program.bin exists; it also needs sd:/fsa/ds/menu.bin (both made by
   tools/ds_pack.py) and sd:/haxxstation.nds (DS Download Station Vol. 1, US). The radio is then
   taken from the console's Wi-Fi, so the network log needs a wired adapter. */
#include <gccore.h>
#include <ogc/machine/processor.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../../tests/ds_wireless/ds/common/events.h"
#include "ds_image.h"

void shim_active(void); /* dim.c */

enum {
    NONE, GETNAME, SENDRSA, IDLERSA, SENDDATA, POSTSEND, /* a DS downloading */
    MENUWAIT, MENULENIDLE, MENULEN, MENUWAITLEN, MENUDATAIDLE, MENUDATA, MENUIDLE, /* the station client */
    WAITSELECT, DATALENIDLE, DATALEN, DATAWAITLEN, DATAIDLE, SENDFILE, POST,
    LINK, /* our program */
};
static const char *const names[] = { "no DS", "asking its name", "sending the signature", "signature sent",
    "sending the station client", "station client sent", "station client joined", "menu", "menu length",
    "menu length sent", "menu", "sending the menu", "menu packet sent", "waiting for the request", "program",
    "program length", "program length sent", "program", "sending our program", "our program sent", "linked" };

#define FILE_MAX (512 * 1024)
#define MENU_MAX 0x1000
static u8 *haxx, *signed_, *blocks; /* MEM2 */
static u32 haxx_len, blocks_len, menu_len;
static u8 menu[MENU_MAX];
static u8 hdr[0x160], rsa[0x88];

static s32 wd = -1, heap, rights;
static u8 gameinfo[0x500] ATTRIBUTE_ALIGN(32);
static volatile int quitting;

typedef struct {
    u8 mac[6];                /* a DS that comes back gets its place back */
    volatile int state, chan; /* chan: its number on the radio, 0 while it is away */
    /* replies counted, never cleared: one that arrives while its command is still being sent must count */
    volatile u32 answers;
    volatile u32 idle, data_pos, data_off, asked; /* asked: requests for a block of the station client */
    volatile u64 heard, joined_at, answered_at;
    char name[11];
    volatile u8 name_parts;
    int count;                    /* the sender's sendVal: answers to the station packet being sent */
    volatile int got, send_error; /* its gotResponse: an answer since the last send */
    u8 packet;
    u64 due; /* when the next command goes */
    /* Button changes for the game, which takes one a frame; full, the DS is left to send again. */
    volatile u16 keys, changed[32];
    volatile u32 change_in, change_out, replies, changes;
    volatile u8 ev_last;
    /* the stream: what is in tx from tx_out on isn't known to have arrived */
    u8 tx[4096];
    volatile u32 tx_in, tx_out;
    /* for the log: where each record in tx ends and when the game wrote it; ages of those that arrived, in frames */
    struct { u32 end, us; } mark[128];
    u32 mark_in, mark_out, age[5], oldest;
    volatile u16 session; /* its program's; another one starts from nothing */
    /* for the log: since the last state change, and at the last report */
    u32 n_sends, n_during, send_us, said;
    volatile u32 n_errors;
    int last;
    u64 reported;
} Ds;
#define DS_MAX 4
static Ds ds[DS_MAX];
#define EACH_DS(d) for (Ds *d = ds; d < ds + DS_MAX; d++)
#define NUMBER(d) ((int)((d) - ds) + 1)
static lwp_t sender;

/* From the 64-bit clock: the 32-bit one wraps every 71 s, and the radio's time would jump. */
static u16 beacon_time(void) { return ticks_to_microsecs(gettime()) / 64; }

static u32 since_join(const Ds *d) { return ticks_to_millisecs(gettime() - d->joined_at); }

/* The last frames both ways, for the log when a DS stops answering in the middle of a program. */
typedef struct {
    u32 us;
    int result; /* a send's; -999: received */
    u8 ds, count;
    u16 pos, len;
    u8 data[14];
} Trace;
#define TRACES 160 /* about 0.4 s */
static Trace trace[TRACES];
static volatile u32 traced;
static int trace_shown;

static void trace_add(int ds, int result, int pos, int count, int len, const u8 *data) {
    u32 level;
    _CPU_ISR_Disable(level);
    Trace *t = &trace[traced++ % TRACES];
    _CPU_ISR_Restore(level);
    t->us = ticks_to_microsecs(gettime()), t->ds = ds, t->result = result, t->pos = pos, t->count = count, t->len = len;
    memcpy(t->data, data, sizeof t->data);
}

static void trace_show(void) {
    for (u32 i = traced < TRACES ? 0 : traced - TRACES, end = traced; i < end; i++) {
        const Trace *t = &trace[i % TRACES];
        const u8 *b = t->data;
        SYS_Report("trace %u ds%d %s %d: %x/%d, %u bytes, %02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x %02x%02x\n",
                   t->us, t->ds, t->result == -999 ? "got" : "sent", t->result, t->pos, t->count, t->len, b[0], b[1], b[2],
                   b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13]);
    }
}

static Ds *on_channel(int c) {
    if (c) EACH_DS(d) if (d->chan == c) return d;
    return NULL;
}

static void go(Ds *d, int next) {
    d->idle = 0;
    d->state = next;
}

/* The DS on channel c starts over, in its own place, a new one, or that of the one longest gone. */
static void joined(int c, const u8 *mac) {
    Ds *to = NULL, *old = on_channel(c);
    if (old) old->chan = 0, go(old, NONE);
    EACH_DS(d) if (!memcmp(d->mac, mac, 6)) to = d;
    if (!to) EACH_DS(d) if (!d->chan && (!to || d->heard < to->heard)) to = d;
    if (!to) return; /* a fifth */
    memcpy(to->mac, mac, 6);
    to->heard = to->joined_at = to->answered_at = gettime();
    to->count = to->asked = 0;
    to->name_parts = 0;
    memset(to->name, 0, sizeof to->name);
    to->ev_last = to->keys = 0;
    to->change_out = to->change_in;
    to->changed[to->change_in++ % 32] = 0; /* the game lets go of what the last one held */
    to->due = 0;
    go(to, GETNAME);
    to->chan = c;
    SYS_Report("ds%d: joined, channel %d\n", NUMBER(to), c);
}

static void *notify_thread(void *arg) {
    static u8 req[0x94] ATTRIBUTE_ALIGN(32);
    static ioctlv vec ATTRIBUTE_ALIGN(32);
    while (!quitting) {
        vec.data = req;
        vec.len = sizeof req;
        if (IOS_Ioctlv(wd, 0x8001, 0, 1, &vec) != 0) { usleep(100000); continue; }
        s32 code;
        u16 c;
        memcpy(&code, req, 4);
        memcpy(&c, req + 0xE, 2);
        Ds *d = on_channel(c);
        if (code == 0 && c) {
            joined(c, req + 8);
        } else if (code == 1 && d) {
            SYS_Report("ds%d: left after %u ms: packet %x, off %u of %u, last reply %u ms before (heard %u ms)\n",
                       NUMBER(d), since_join(d), d->data_pos, d->data_off, haxx_len,
                       (unsigned)ticks_to_millisecs(gettime() - d->answered_at),
                       (unsigned)ticks_to_millisecs(gettime() - d->heard));
            d->chan = 0;
            go(d, NONE);
        } else if (code == 5) { /* a send some DS didn't answer; it doesn't say which */
            EACH_DS(e) if (e->chan) e->send_error = 1, e->n_errors++;
        }
    }
    return arg;
}

/* A reply to a Download Play or Download Station command: b is the DS's data, a length, a port, bytes. */
static void download_reply(Ds *d, const u8 *b) {
    int port = b[1] & 0xF, state = d->state;
    u8 reply = b[2], part = b[3];
    if (port != 1) {
        if (port == 0xD && state == MENUWAIT && !memcmp(b + 2, "demomenu", 8)) go(d, MENULENIDLE);
        else if (port == 0xE && (state == MENULEN || state == MENUWAITLEN)) go(d, MENUDATAIDLE);
        else if (port == 0xD && state == WAITSELECT && !memcmp(b + 2, "file.nds", 8)) {
            d->data_pos = 0xFFFE;
            go(d, DATALENIDLE);
        } else if (port == 0xF && (state == DATALEN || state == DATAWAITLEN)) go(d, DATAIDLE);
        return;
    }
    if (state == GETNAME && reply == 7 && part < 5) {
        d->name_parts |= 1 << part;
        if (part) {
            int at = (part - 1) * 3;
            d->name[at] = b[4];
            if (part < 4) d->name[at + 1] = b[6], d->name[at + 2] = b[8];
        }
        if (d->name_parts == 0x1F) {
            d->data_pos = d->data_off = 0;
            go(d, SENDRSA);
        }
    } else if (state == SENDRSA && reply == 8) {
        /* the station client calls itself ten spaces */
        go(d, memcmp(d->name, "          ", 10) ? IDLERSA : MENUWAIT);
    } else if (state == IDLERSA) {
        if (++d->idle >= 60) go(d, SENDDATA);
    } else if (state == SENDDATA) {
        if (reply == 9) {
            d->asked++;
            d->answered_at = gettime();
            d->data_pos = b[5] | b[6] << 8; /* the block it wants: 0 is the header */
            if (d->data_pos) d->data_off = DS_BLOCK * (d->data_pos - 1);
        } else if (reply == 10) {
            go(d, POSTSEND);
        }
    } else if (state == POSTSEND && reply == 11) {
        SYS_Report("ds%d: it has the station client\n", NUMBER(d));
        d->chan = 0;
        go(d, NONE);
    } else if (state == MENULENIDLE || state == DATALENIDLE) {
        if (++d->idle >= 10) go(d, state == MENULENIDLE ? MENULEN : DATALEN);
    } else if (state == MENUDATAIDLE) {
        if (++d->idle >= 60) go(d, MENUDATA);
    } else if (state == MENUIDLE || state == DATAIDLE) {
        if (++d->idle >= 5) go(d, state == MENUIDLE ? MENUDATA : SENDFILE);
    } else {
        d->got = 1;
        d->answers++;
        d->answered_at = gettime();
    }
}

/* Counts the records that have arrived by how long that took, until the DS's reply. */
static void count_ages(Ds *d) {
    u32 level;
    _CPU_ISR_Disable(level); /* the other threads add and report */
    for (; d->mark_out != d->mark_in && (s32)(d->tx_out - d->mark[d->mark_out % 128].end) >= 0; d->mark_out++) {
        u32 us = (u32)ticks_to_microsecs(gettime()) - d->mark[d->mark_out % 128].us, frames = us / 16683;
        d->age[frames < 2 ? 0 : frames < 5 ? 1 : frames < 10 ? 2 : frames < 20 ? 3 : 4]++;
        if (us > d->oldest) d->oldest = us;
    }
    _CPU_ISR_Restore(level);
}

/* A reply from our program: 0x81 (port 1), "FP", number, button changes (events.h), how much of the stream it
   has, its session. */
static int link_reply(Ds *d, const u8 *b, int len) {
    for (int i = 0; i + 29 <= len; i++) {
        if (memcmp(b + i, "\x81" "FP", 3)) continue;
        u16 at = b[i + 25] | b[i + 26] << 8, session = b[i + 27] | b[i + 28] << 8;
        if (d->session != session) {
            u32 level;
            _CPU_ISR_Disable(level);
            d->session = session;
            d->tx_in = d->tx_out = at;
            d->mark_out = d->mark_in;
            _CPU_ISR_Restore(level);
        }
        u16 more = at - d->tx_out;
        if (more <= d->tx_in - d->tx_out) d->tx_out += more;
        count_ages(d);
        if (d->state != LINK) {
            SYS_Report("ds%d: our program is running, linked\n", NUMBER(d));
            go(d, LINK);
        }
        d->replies++;
        if (b[i + 6] <= EV_PER_REPLY)
            for (int k = 0; k < b[i + 6]; k++) {
                const u8 *c = b + i + 7 + 3 * k;
                if (d->change_in - d->change_out >= 32) break;
                if (!evTake((u8 *)&d->ev_last, b[i + 5] + k)) continue;
                d->keys = c[0] | c[1] << 8;
                d->changed[d->change_in % 32] = d->keys;
                d->change_in++;
                d->changes++;
                if (d->keys & 0x3FF) shim_active();
            }
        return 1;
    }
    return 0;
}

/* What came back for one command: a header with how many replies and the size of each, then for each its
   length, signal, the DS's channel, 0 and the data. A DS that didn't answer has none. */
static void received(const u8 *b, int len) {
    if (len < 10) return;
    int count = b[4] << 8 | b[5], size = b[6] << 8 | b[7];
    /* until well into the silence: its header, then its first reply's */
    EACH_DS(d) if (d->chan && d->state == SENDFILE && !trace_shown) {
        u8 head[14];
        memcpy(head, b, 6);
        memcpy(head + 6, b + 0xA, 2); /* its length */
        memcpy(head + 8, b + 0x12, 6);
        trace_add(NUMBER(d), -999, d->data_pos, d->got, len, head);
        break;
    }
    /* while it downloads a DS may have nothing to say; the wireless driver tells when it goes */
    EACH_DS(d) if (d->chan && d->state != LINK) d->heard = gettime();
    for (const u8 *r = b + 10; count-- > 0 && size > 8 && r + size <= b + len; r += size) {
        Ds *d = on_channel(r[4] << 8 | r[5]);
        int n = r[0] << 8 | r[1];
        if (!d) continue;
        d->heard = gettime();
        if (n > size - 8) n = size - 8;
        if (!link_reply(d, r + 8, n) && n >= 10 && r[8] == 4) download_reply(d, r + 8);
    }
}

static void *recv_thread(void *arg) {
    static u8 buf[0x2000] ATTRIBUTE_ALIGN(32);
    static ioctlv vec ATTRIBUTE_ALIGN(32);
    while (!quitting) {
        vec.data = buf;
        vec.len = sizeof buf;
        s32 len = IOS_Ioctlv(wd, 0x8000, 0, 1, &vec);
        if (len <= 0) { usleep(1000); continue; }
        received(buf, len);
    }
    return arg;
}

/* For the game. A DS not heard for a second counts as unplugged: the longest gap measured was 0.15 s. */
int ds_linked(int i) {
    u32 level;
    _CPU_ISR_Disable(level); /* heard is two words */
    u64 last = ds[i].heard;
    _CPU_ISR_Restore(level);
    return ds[i].state == LINK && ds[i].chan && ticks_to_millisecs(gettime() - last) < 1000;
}

/* Which start of its program this is. */
unsigned ds_session(int i) { return ds[i].session; }

/* Bytes of the stream it hasn't got yet. */
unsigned ds_pending(int i) { return ds[i].tx_in - ds[i].tx_out; }

/* Adds to the stream, waiting for room. All or nothing: 0 if the DS is gone, started over or takes nothing for 5 s. */
int ds_send(int i, unsigned session, const u8 *data, u32 n) {
    Ds *d = &ds[i];
    for (u64 start = gettime();; usleep(1000)) {
        if (!ds_linked(i) || ticks_to_millisecs(gettime() - start) > 5000) return 0;
        u32 level, room;
        _CPU_ISR_Disable(level); /* a new session clears it */
        int same = d->session == session;
        room = sizeof d->tx - (d->tx_in - d->tx_out);
        if (same && room >= n) {
            for (u32 k = 0; k < n; k++) d->tx[(d->tx_in + k) % sizeof d->tx] = data[k];
            d->tx_in += n;
            if (n > 1 && n < 256 && d->mark_in - d->mark_out < 128) { /* a record, not the program */
                d->mark[d->mark_in % 128].end = d->tx_in;
                d->mark[d->mark_in++ % 128].us = ticks_to_microsecs(start);
            }
        }
        _CPU_ISR_Restore(level);
        if (!same) return 0;
        if (room >= n) return 1;
    }
}

/* The next change of buttons and of what its GBA program answers (ds/arm9/source/gba.c), if there is one. */
void ds_keys(int i, unsigned *now) {
    Ds *d = &ds[i];
    if (d->change_out == d->change_in) return;
    *now = d->changed[d->change_out % 32];
    d->change_out++;
}

static void put_le16(u8 *p, u32 v) { p[0] = v, p[1] = v >> 8; }

/* 0x220 bytes each from the IOS heap, the frame at 0 and the radio's settings at 0x200: the largest reply
   at 0x207 and the DSes that shall answer at 0x208. The link's copies go in between a download's packets. */
static u8 *cmd, *link_cmd;
static int transmit(u8 *c, u32 len, u32 to) {
    c[0x208] = to >> 8;
    c[0x209] = to;
    IOS_IoctlvFormat(heap, wd, 0x1010, "h:", beacon_time());
    return IOS_IoctlvFormat(heap, wd, 0x1008, "dd:", c, len, c + 0x200, 0x10);
}

/* cmd to one DS. All but the empty command (4 bytes) end with whom they are for: every DS hears them. */
static void send(Ds *d, u32 len) {
    u32 to = 1 << d->chan, before = d->answers;
    u64 start = gettime();
    if (len > 4) put_le16(cmd + len - 2, to);
    int result = transmit(cmd, len, to);
    if (d->state == SENDFILE) trace_add(NUMBER(d), result, d->data_pos, d->count, len, cmd);
    d->send_us += ticks_to_microsecs(gettime() - start);
    d->n_sends++;
    if (d->answers != before) d->n_during++;
}

/* Download packets carry a number: the radio drops a repeat of the same one. */
static void send_numbered(Ds *d, u32 len) { /* len: everything before the number */
    cmd[len] = d->packet++;
    send(d, len + 3);
}

/* Most numbers in these packets are little-endian, the DS's way; a station packet's trailing one isn't. */
static void put_le32(u8 *p, u32 v) { put_le16(p, v), put_le16(p + 2, v >> 16); }

/* A station packet goes until the DS has answered it `times` times: the sender's sendTimes, step for
   step. The turn that sees the last answer sends nothing, and the next one says it is done. */
static int sent_times(Ds *d, u32 len, int times) {
    if (d->count >= times) {
        d->count = 0;
        return 1;
    }
    if (d->count && d->got && !d->send_error) d->got = 0, d->count++;
    if (d->count < times) {
        d->send_error = 0;
        send(d, len);
        d->got = 0; /* only an answer after this send counts */
        if (!d->count) d->count = 1;
    }
    return 0;
}

static void station_length(Ds *d, u32 len, int which, int next) {
    cmd[0] = 0x0D, cmd[1] = 0x02;
    put_le32(cmd + 2, len);
    cmd[6] = cmd[7] = which;
    if (sent_times(d, 10, 32)) go(d, next);
}

/* One station packet of src: port, halfwords, number, up to chunk bytes, number again. Before the
   program goes a packet of zeros numbered 0xFFFE; after the last bytes, an empty one numbered 0xFFFF.
   Returns 1 when that one has gone. */
static int station_data(Ds *d, const u8 *src, u32 len, int port, u32 chunk, int idle_state) {
    int zeros = d->data_pos == 0xFFFE;
    u32 left = len - d->data_off, n = zeros ? 0x1E : left > chunk ? chunk : left;
    cmd[0] = port;
    cmd[1] = n / 2 + 1;
    put_le16(cmd + 2, d->data_pos);
    if (zeros) memset(cmd + 4, 0, n);
    else memcpy(cmd + 4, src + d->data_off, n);
    cmd[4 + n] = d->data_pos >> 8, cmd[5 + n] = d->data_pos;
    if (!sent_times(d, n + 8, zeros || !d->data_pos || left <= chunk ? 32 : 2)) return 0;
    if (zeros) d->data_pos = d->data_off = 0;
    else if (!n) return 1;
    else if (left <= chunk) d->data_pos = 0xFFFF, d->data_off = len, go(d, idle_state);
    else d->data_pos++, d->data_off += n;
    return 0;
}

/* The part of the stream each linked DS lacks, from at on: channel, bytes, position, session, 0, the bytes and one
   more if they are odd. Ends with a channel 0. Returns the end. */
static u32 link_stream(u32 at) {
    int want = 0, room = 440;
    EACH_DS(d) want += d->chan && d->state == LINK && d->tx_in != d->tx_out;
    EACH_DS(d) {
        u32 level;
        _CPU_ISR_Disable(level); /* a new session clears it */
        u32 from = d->tx_out, n = d->tx_in - from;
        u16 session = d->session;
        _CPU_ISR_Restore(level);
        if (!want || !n || !d->chan || d->state != LINK) continue;
        u32 most = room / want < 250 ? room / want : 250;
        if (n > most) n = most;
        want--, room -= n;
        u8 *p = link_cmd + at;
        p[0] = d->chan, p[1] = n, put_le16(p + 2, from), p[4] = session, p[5] = 0;
        for (u32 k = 0; k < n; k++) p[6 + k] = d->tx[(from + k) % sizeof d->tx];
        if (n & 1) p[6 + n] = 0;
        at += 6 + ((n + 1) & ~1);
    }
    put_le16(link_cmd + at, 0);
    return at + 2;
}

/* Our program: "FSAW", number, no log wanted, 'C' (the version: see OP_CHANGES) and for each channel from 1 the last button change taken, then
   the streams. One command for all of them, 60 times a second 4 of them 3 ms apart. Returns microseconds to the
   next. */
static u32 link_step(void) {
    static u16 seq;
    static int copy;
    static u64 start;
    u32 to = 0;
    memset(link_cmd, 0, 26);
    memcpy(link_cmd + 1, "\x01" "FSAW", 5);
    link_cmd[10] = 'C';
    EACH_DS(d) {
        int c = d->chan;
        /* No name after a second: perhaps our program, whose one reply on joining got lost. It answers
           only its own commands. */
        if (!c || (d->state != LINK && (d->state != GETNAME || d->name_parts || since_join(d) <= 1000))) continue;
        to |= 1 << c;
        link_cmd[10 + c] = d->ev_last;
    }
    if (!to) return copy = 0, 5000;
    if (!++seq) seq = 1;
    put_le16(link_cmd + 6, seq);
    if (!copy) start = gettime();
    u32 end = link_stream(26);
    put_le16(link_cmd + end, to);
    link_cmd[0] = (end - 2) / 2; /* halfwords between these two bytes and the last two */
    transmit(link_cmd, end + 2, to);
    copy = (copy + 1) % 4;
    if (copy) return 3000;
    u32 took = ticks_to_microsecs(gettime() - start);
    return took < 16667 ? 16667 - took : 0;
}

/* One command for the state a DS is in. Returns how long to wait before the next, microseconds. */
static u32 step(Ds *d) {
    switch (d->state) {
    case GETNAME:
        memcpy(cmd, "\x11\x01\x01\x00\x02", 6);
        send(d, 6);
        return 6000;
    case SENDRSA: {
        memset(cmd, 0, 0x200);
        memcpy(cmd, "\x11\x73\x03", 3);
        memcpy(cmd + 0x3, hdr + 0x24, 4);       /* ARM9 entry */
        memcpy(cmd + 0x7, hdr + 0x34, 4);       /* ARM7 entry */
        put_le32(cmd + 0xF, 0x027FFE00);        /* where the header goes, twice */
        put_le32(cmd + 0x13, 0x027FFE00);
        put_le32(cmd + 0x17, 0x160);            /* its length */
        memcpy(cmd + 0x1F, hdr + 0x28, 4);      /* ARM9 destination, twice, and size */
        memcpy(cmd + 0x23, hdr + 0x28, 4);
        memcpy(cmd + 0x27, hdr + 0x2C, 4);
        put_le32(cmd + 0x2F, 0x022C0000);       /* ARM7 loads here first */
        memcpy(cmd + 0x33, hdr + 0x38, 4);
        memcpy(cmd + 0x37, hdr + 0x3C, 4);
        put_le32(cmd + 0x3B, 1);
        memcpy(cmd + 0x3F, rsa, sizeof rsa);
        send_numbered(d, 0xE7);
        return 6000;
    }
    case SENDDATA: {
        u32 pos = d->data_pos, off = d->data_off;
        memset(cmd, 0, 0x200);
        memcpy(cmd, pos ? "\x11\xF8\x04\x00\x00" : "\x11\xB3\x04\x00\x00", 5);
        put_le16(cmd + 5, pos);
        if (!pos) memcpy(cmd + 7, hdr, 0x160);
        else if (off + DS_BLOCK <= blocks_len) memcpy(cmd + 7, blocks + off, DS_BLOCK);
        send_numbered(d, pos ? 7 + DS_BLOCK : 0x167);
        return 6000;
    }
    case POSTSEND:
        memcpy(cmd, "\x11\x01\x05\x00\x02", 6);
        send(d, 6);
        return 6000;
    case MENULEN:
        station_length(d, menu_len, 0, MENUWAITLEN);
        return 6000;
    case MENUDATA:
        if (station_data(d, menu, menu_len, 0x1E, 0x1E, MENUIDLE)) go(d, WAITSELECT);
        return 2500;
    case DATALEN:
        station_length(d, haxx_len, 1, DATAWAITLEN);
        return 6000;
    case SENDFILE: {
        u32 was = d->data_pos;
        if (station_data(d, haxx, haxx_len, 0x1F, 0x7E, DATAIDLE)) {
            SYS_Report("ds%d: our program sent\n", NUMBER(d));
            go(d, POST);
        }
        return d->data_pos != was && d->data_pos != 0xFFFF ? 0 : 2400; /* the next packet at once */
    }
    default:
        memcpy(cmd, "\x01\x01\x00", 4);
        send(d, 4);
        return 6000;
    }
}

static void beacon(void) {
    static u8 time[32] ATTRIBUTE_ALIGN(32);
    static ioctlv vec[2] ATTRIBUTE_ALIGN(32);
    static int i;
    u16 t = beacon_time();
    memcpy(time, &t, 2);
    u8 *info = gameinfo + (i << 7);
    info[0xB] = 3;
    vec[0].data = time;
    vec[0].len = 2;
    vec[1].data = info;
    vec[1].len = 0x80;
    IOS_Ioctlv(wd, 0x1006, 2, 0, vec);
    i = (i + 1) % 10;
}

static void report(Ds *d, u64 now) {
    if (d->state != d->last) {
        SYS_Report("ds%d %u ms: %s (%u sends of %u us, %u answered during the send, %u answers, %u errors)\n", NUMBER(d),
                   since_join(d), names[d->last = d->state], d->n_sends, d->n_sends ? d->send_us / d->n_sends : 0,
                   d->n_during, d->answers - d->said, d->n_errors);
        d->n_sends = d->n_during = d->n_errors = d->send_us = 0;
        d->said = d->answers;
    }
    if (d->state == SENDFILE && d->answers != d->said) { /* once it has begun */
        u64 last_answer = d->answered_at;
        u32 quiet = ticks_to_millisecs(gettime() - last_answer);
        if (quiet < 250) trace_shown = 0;
        else if (!trace_shown) trace_shown = 1, SYS_Report("ds%d: no answer for %u ms\n", NUMBER(d), quiet), trace_show();
    }
    if (ticks_to_secs(now - d->reported) < (d->state == LINK ? 5 : 2)) return;
    d->reported = now;
    if (d->state == LINK)
        SYS_Report("ds%d link: %u replies, %u changes, keys %04x, %u bytes sent, %u waiting\n", NUMBER(d), d->replies,
                   d->changes, d->keys, d->tx_out, d->tx_in - d->tx_out);
    if (d->state == LINK) {
        u32 level, age[5], oldest;
        _CPU_ISR_Disable(level);
        memcpy(age, d->age, sizeof age), oldest = d->oldest;
        memset(d->age, 0, sizeof d->age), d->oldest = 0;
        _CPU_ISR_Restore(level);
        SYS_Report("ds%d age: under 2 frames %u, 5: %u, 10: %u, 20: %u, more: %u, oldest %u ms\n", NUMBER(d), age[0], age[1],
                   age[2], age[3], age[4], oldest / 1000);
    }
    if (d->state == SENDDATA)
        SYS_Report("ds%d %u ms: block %u of %u, asked %u times, last %u ms ago, %u sends, %u errors\n", NUMBER(d),
                   since_join(d), d->data_pos, blocks_len / DS_BLOCK, d->asked,
                   (unsigned)ticks_to_millisecs(gettime() - d->answered_at), d->n_sends, d->n_errors);
}

/* Sends what is due. Returns microseconds until something is again. */
static u32 turn(void) {
    static u64 beaconed, link_due;
    u64 now = gettime();
    int downloading = 0;
    EACH_DS(d) {
        report(d, now);
        /* a DS that went without a word: listen for the next. heard is read first: a frame that comes in
           between would put it after the time, and the difference would wrap */
        u64 last_heard = d->heard;
        if (d->chan && ticks_to_millisecs(gettime() - last_heard) > 5000) {
            SYS_Report("ds%d: silent\n", NUMBER(d));
            d->chan = 0;
            go(d, NONE);
        }
        downloading |= d->chan && d->state != LINK;
    }
    /* not during a transfer; our program's link keeps them, as the link test does */
    if (!downloading && ticks_to_millisecs(now - beaconed) >= 200) beacon(), beaconed = now;
    if (gettime() >= link_due) {
        u32 wait = link_step();
        link_due = gettime() + microsecs_to_ticks(wait);
    }
    u64 next = link_due;
    EACH_DS(d) {
        if (!d->chan || d->state == LINK) continue;
        if (gettime() >= d->due) {
            u32 wait = step(d);
            d->due = gettime() + microsecs_to_ticks(wait);
        }
        if (d->due < next) next = d->due;
    }
    now = gettime();
    return next > now ? ticks_to_microsecs(next - now) : 0;
}

static void *send_thread(void *arg) {
    while (!quitting) usleep(turn());
    return arg;
}

/* NCD hands the wireless driver to us and takes it back. */
static s32 ncd(int ioctl, s32 give) {
    static u8 in[32] ATTRIBUTE_ALIGN(32), out[32] ATTRIBUTE_ALIGN(32);
    static ioctlv vec[2] ATTRIBUTE_ALIGN(32);
    s32 fd = IOS_Open("/dev/net/ncd/manage", 0);
    if (fd < 0) return fd;
    memcpy(in, &give, 4);
    vec[0].data = in, vec[0].len = 4;
    vec[1].data = out, vec[1].len = sizeof out;
    s32 r = ioctl == 1 ? IOS_Ioctlv(fd, 1, 0, 1, vec + 1) : IOS_Ioctlv(fd, 2, 1, 1, vec);
    IOS_Close(fd);
    s32 result;
    memcpy(&result, out, 4);
    return r < 0 ? r : result;
}

static void name16(u8 *at, const char *s) {
    while (*s) *at = *s++, at += 2;
}

/* The beacon: the Download Station's game ID, an icon, our names, in ten checksummed pieces. */
static int start_host(const u8 *palette, const u8 *tiles) {
    wd = IOS_Open("/dev/net/wd/command", 0x10001);
    if (wd < 0) return wd;
    u8 *tmp = iosAlloc(heap, 0x1A0);
    memset(tmp, 0, 0x90);
    IOS_IoctlvFormat(heap, wd, 0x100E, ":d", tmp, 0x90); /* get info */
    memset(tmp, 0, 0x1A0);
    tmp[0xAD] = 4;    /* timeout */
    tmp[0xAF] = 0xC8; /* beacon period 200 ms */
    tmp[0xB0] = 0xF;  /* max 15 nodes */
    u32 mask_a = 0x3007F;
    memcpy(tmp + 0x180, &mask_a, 4);
    s32 r = IOS_IoctlvFormat(heap, wd, 0x1004, "dd:", tmp, 0x180, tmp + 0x180, 8); /* set config */
    iosFree(heap, tmp);
    if (r < 0) return r;

    u8 *g = gameinfo;
    g[0] = 1, g[2] = 1, g[3] = 8;
    g[4] = 0x20, g[5] = 1, g[6] = 0x40; /* game ID (WII_GAME_ID in our program) */
    u16 tgid = gettick();
    g[8] = tgid >> 8, g[9] = tgid;
    g[0xC] = 0xF0, g[0xD] = 1, g[0xE] = 8;
    IOS_IoctlvFormat(heap, wd, 0x1006, "hd:", beacon_time(), g, 0x80);
    g[0xA] = 0x70, g[0xB] = 3;
    g[0x10] = 0x20, g[0x11] = 1, g[0x12] = 0x40;
    if ((r = IOS_IoctlvFormat(heap, wd, 0x1002, "i:", 1)) < 0) return r; /* link state up */
    for (int i = 0; (r = IOS_Ioctlv(wd, 0x1003, 0, 0, NULL)) == 0 && i < 2000; i++) usleep(1000);
    if (r != 1) return r ? r : -1;

    memcpy(g + 0x1E, palette, 0x20);
    static const u16 at[] = { 0x3E, 0x9E, 0x11E, 0x19E, 0x21E, 0x29E }, len[] = { 0x42, 0x62, 0x62, 0x62, 0x62, 0x36 };
    for (int i = 0, from = 0; i < 6; from += len[i++]) memcpy(g + at[i], tiles + from, len[i]);
    g[0x2D5] = 7;
    name16(g + 0x2D6, "FSA Wii");
    g[0x2EA] = 1; /* players */
    name16(g + 0x2EC, "Four Swords");
    name16(g + 0x36A, "Player screen");

    u8 base[0x1E];
    memcpy(base, g, sizeof base);
    memset(g, 0, sizeof base);
    for (int i = 0; i < 10; i++) {
        u8 *p = g + (i << 7);
        memcpy(p, base, sizeof base);
        if (i == 9) p[0x14] = 2;
        p[0x17] = i;
        if (i < 9) p[0x1A] = i, p[0x1B] = 9;
        p[0x1C] = i < 8 ? 0x62 : i == 8 ? 0x48 : 1;
        u32 sum = 0;
        for (int j = 0x1A; j < 0x80; j += 2) sum += *(u16 *)(p + j);
        sum = ~(sum + sum / 0x10000);
        p[0x18] = sum >> 8, p[0x19] = sum;
    }
    return 0;
}

static u32 read_file(const char *path, u8 *out, u32 max) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    u32 n = fread(out, 1, max, f);
    if (fgetc(f) != EOF) n = 0; /* too big */
    fclose(f);
    return n;
}

/* From main(), before the game. A failure leaves the game running without a DS. */
void ds_start(void) {
    if (access("sd:/fsa/ds/program.bin", F_OK) != 0) return;
    u32 level; /* from the bottom of MEM2's free space, as the network log does */
    _CPU_ISR_Disable(level);
    u8 *mem = (u8 *)(((u32)SYS_GetArena2Lo() + 31) & ~31u);
    SYS_SetArena2Lo(mem + 3 * FILE_MAX);
    _CPU_ISR_Restore(level);
    haxx = mem, signed_ = haxx + FILE_MAX, blocks = signed_ + FILE_MAX;

    haxx_len = read_file("sd:/fsa/ds/program.bin", haxx, FILE_MAX);
    menu_len = read_file("sd:/fsa/ds/menu.bin", menu, MENU_MAX);
    static u8 palette[0x20], tiles[0x200];
    FILE *rom = fopen("sd:/haxxstation.nds", "rb");
    u32 len = 0;
    if (rom) {
        len = ds_station_file(rom, "ds_demo_client.srl", signed_, FILE_MAX);
        if (!ds_station_file(rom, "icon.nbfp", palette, sizeof palette) ||
            !ds_station_file(rom, "icon.nbfc", tiles, sizeof tiles))
            len = 0;
        fclose(rom);
    }
    blocks_len = ds_blocks(signed_, len, blocks, FILE_MAX);
    u32 end = len >= 0x160 ? signed_[0x80] | signed_[0x81] << 8 | signed_[0x82] << 16 : len;
    if (!haxx_len || !menu_len || !blocks_len || end + sizeof rsa > len || memcmp(signed_ + end, "ac", 2)) {
        SYS_Report("ds: off: program.bin %u, menu.bin %u, haxxstation.nds %u bytes\n", haxx_len, menu_len,
                   blocks_len);
        return;
    }
    memcpy(hdr, signed_, sizeof hdr);
    memcpy(rsa, signed_ + end, sizeof rsa);

    heap = iosCreateHeap(0x4000);
    cmd = iosAlloc(heap, 0x220);
    link_cmd = iosAlloc(heap, 0x220);
    memset(cmd, 0, 0x220);
    memset(link_cmd, 0, 0x220);
    cmd[0x207] = 0xC;
    link_cmd[0x207] = 0x26;
    u32 out = 0;
    s32 kd = IOS_Open("/dev/net/kd/request", 0);
    if (kd >= 0) IOS_Ioctl(kd, 1, NULL, 0, &out, 4), IOS_Close(kd); /* stop WiiConnect24 */
    rights = ncd(1, 0);
    int r = rights < 0 ? rights : start_host(palette, tiles);
    if (r < 0) {
        SYS_Report("ds: off: the wireless driver said %d\n", r);
        return;
    }
    static u8 stacks[3][16 * 1024] ATTRIBUTE_ALIGN(8);
    static lwp_t a, b;
    /* the sender's: notifications at the main thread's priority, the frames above everything */
    LWP_CreateThread(&a, notify_thread, NULL, stacks[0], sizeof stacks[0], 64);
    LWP_CreateThread(&b, recv_thread, NULL, stacks[1], sizeof stacks[1], 127);
    LWP_CreateThread(&sender, send_thread, NULL, stacks[2], sizeof stacks[2], 127);
    SYS_Report("ds: waiting for a DS\n");
}

/* Before leaving: give the radio back. */
void ds_stop(void) {
    if (!sender) return;
    quitting = 1;
    LWP_JoinThread(sender, NULL);
    IOS_IoctlvFormat(heap, wd, 0x1002, "i:", 0);
    IOS_Close(wd); /* the two receiving threads get errors and end */
    ncd(2, rights);
}
