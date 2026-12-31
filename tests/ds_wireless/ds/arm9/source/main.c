#include <calico.h>
#include <nds.h>
#include <fat.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "status.h"

static Status s_status __attribute__((aligned(32)));

// make PLAY=1: the buttons are the game's, so none of them does anything here.
#ifdef PLAY
#define keysDown() 0
#endif

#define LOG_PATH "/fsa_wltest_ds.log"

static Stream s_stream __attribute__((aligned(32)));

static Update s_up __attribute__((aligned(32)));

static u32 crc32of(const u8* p, u32 n) {
    u32 c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320 & -(c & 1));
    }
    return ~c;
}

// Over the running program's file, keeping the old one as .bak. Returns what happened.
static const char* writeUpdate(const char* path) {
    char tmp[300], bak[300];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    snprintf(bak, sizeof bak, "%s.bak", path);
    DC_InvalidateRange(s_up.data, (s_up.total + 31) & ~31);
    if (!s_up.total) return "Wii has no file";
    if (crc32of(s_up.data, s_up.total) != s_up.crc) return "bad CRC, not written";
    FILE* f = fopen(tmp, "wb");
    if (!f) return "can't create file";
    bool ok = fwrite(s_up.data, 1, s_up.total, f) == s_up.total;
    if (fclose(f) || !ok) return "write failed";
    remove(bak);
    rename(path, bak); // fails if there was no file there
    if (rename(tmp, path)) return "rename failed";
    return "UPDATED. Power off, start again";
}

// To the flashcart, and into the stream the ARM7 sends to the Wii.
static void logLine(FILE* file, const char* format, ...) {
    char line[256];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    if (file) fputs(line, file);
    if (n >= (int)sizeof line) n = sizeof line - 1;
    if (s_stream.len + n <= STREAM_SIZE) {
        memcpy(s_stream.text + s_stream.len, line, n);
        DC_FlushRange(s_stream.text + s_stream.len, n);
        s_stream.len += n;
        DC_FlushRange(&s_stream.len, sizeof s_stream.len);
    }
}

int main(int argc, char** argv) {
    static const char* const names[] = { "scanning", "joining", "authenticating", "associating",
                                         "LINKED", "no calibration data" };
    consoleDemoInit();
    bool sd = fatInitDefault();
    FILE* log = sd ? fopen(LOG_PATH, "w") : NULL;
    if (log) fclose(log);
    u32 logged = 0, frame = 0;
    time_t linkedAt = 0;
    u32 linked = 0; // seconds; stays at the last value if the link drops
    // The loader says where this program is; without that, assume the card's root.
    const char* self = argc > 0 && argv[0] && strstr(argv[0], ".nds") ? argv[0] : "/fsa_wltest.nds";
    const char* updated = NULL;
#ifdef PLAY
    s_up.manual = 1;
#endif
    DC_FlushRange(&s_up, sizeof s_up);
    bool quitting = false; // START: the log is closed, waiting for the Wii to have all of it
    DC_FlushRange(&s_status, sizeof s_status);
    pxiWaitRemote(PxiChannel_User0);
    DC_FlushRange(&s_stream, 32);
    pxiSend(PxiChannel_User0, (u32)&s_status - MM_MAINRAM);
    pxiSend(PxiChannel_User0, (u32)&s_stream - MM_MAINRAM);
    pxiSend(PxiChannel_User0, (u32)&s_up - MM_MAINRAM);

    while (pmMainLoop()) {
        swiWaitForVBlank();
        scanKeys();
        bool last = (keysDown() & KEY_START) && !quitting; // one more summary, then wait
        if (last) quitting = true;
        if (!s_up.manual ? (keysDown() & KEY_Y) || last : (keysDown() & KEY_Y) && !quitting) {
            s_up.manual = !s_up.manual; // quitting stops the made-up presses, so the log gets through
            DC_FlushRange(&s_up.req, 32);
        }
        DC_InvalidateRange(&s_status, sizeof s_status);
        const Status* s = &s_status;
        if (s->state != ST_LINKED) linkedAt = 0;
        else {
            if (!linkedAt) linkedAt = time(NULL);
            linked = time(NULL) - linkedAt;
        }
        printf("\x1b[0;0HFSA wireless link test 27\n\n");
        printf("state: %-20s\n", s->state <= ST_NO_CALIB ? names[s->state] : "?");
        printf("linked %lu:%02lu   \n", linked / 60, linked % 60);
        printf("scans %lu  beacons %lu\n", s->scans, s->beacons);
        printf("wii %02x:%02x:%02x:%02x:%02x:%02x\n", s->bssid[0], s->bssid[1], s->bssid[2],
               s->bssid[3], s->bssid[4], s->bssid[5]);
        printf("id %u  signal %u\ncommands %lu  replies %lu\nlost %lu      \n\n", s->aid, s->rssi, s->cmds, s->replies, s->lost);
        if (s->fails)
            printf("failures %lu, last while\n%s, code %lu   \n", s->fails,
                   s->fail_state <= ST_NO_CALIB ? names[s->fail_state] : "?", s->fail_code);
        if ((keysDown() & KEY_X) && sd && !s_up.req) {
            s_up.req = 1;
            DC_FlushRange(&s_up.req, 32);
        }
        u32 all = s->cmds + s->lost;
        printf("records %lu  bad %lu   \n", s->diag[44], s->diag[45]);
        printf("heard %lu%%  \n%s  \nwaiting to send: %lu  \n", all ? s->cmds * 100 / all : 0,
               s_up.manual ? "press buttons (Y: auto)" : "auto presses (Y: manual)",
               (s->diag[41] - s->diag[42]) & 0xff);
        printf("\nX updates %s\n", self);
        if (s_up.req) {
            DC_InvalidateRange(&s_up.total, 32);
            printf("%s %lu/%lu   \n", updated ? updated : "receiving", s_up.got, s_up.total);
            if (!updated && s_up.seen && s_up.got >= s_up.total) {
                updated = writeUpdate(self);
                log = sd ? fopen(LOG_PATH, "a") : NULL;
                logLine(log, "update %s: %s, %lu bytes\n", self, updated, s_up.total);
                if (log) fclose(log);
            }
        }
        if (quitting && !last) {
            printf("\nsending log %u/%lu   \nB quits now          \n", s->sent, s_stream.len);
            if (s->sent >= s_stream.len || (keysDown() & KEY_B)) break;
            continue;
        }
        printf("\nlog %s. START quits\n", log ? "on" : "OFF");

        // New events at once, and a summary every ten seconds. Closed each time, so powering off is safe.
        bool second = ++frame % 600 == 0 || last; // summary every 10 s; more often outruns the transfer to the Wii
        u32 n = s->nevents;
        // A failure gets the full counters at once.
        if (n != logged && s->events[(n - 1) % EVENTS].failed) second = true;
        if (second || n != logged) {
            if (log) log = fopen(LOG_PATH, "a");
            if (n - logged > EVENTS) logged = n - EVENTS;
            for (; logged < n; logged++) {
                const Event* e = &s->events[logged % EVENTS];
                logLine(log, "vblank %lu: %s%s, code %u\n", e->vblank, e->failed ? "FAILED while " : "",
                        e->state <= ST_NO_CALIB ? names[e->state] : "?", e->code);
            }
            if (second) {
                logLine(log, "linked %lu:%02lu channel %lu\n", linked / 60, linked % 60, s->channel);
                logLine(log, "fails %lu id %u signal %u commands %lu replies %lu lost %lu regs %04x %04x\n",
                        s->fails, s->aid, s->rssi, s->cmds, s->replies, s->lost, s->reply1, s->reply2);
                logLine(log, "rx frames %lu type %u waits %lu csr %04x/%04x ie %04x if %04x cnt %04x\n",
                        s->rx_frames, s->rx_type, s->alloc_waits, s->readcsr, s->wrcsr, s->ie, s->iflags, s->rxcnt);
                const u32* d = (const u32*)s->diag;
                logLine(log, "irq rxstart %lu rxend %lu txstart %lu cmdframes %lu power %04lx rxcount %lu %lu\nstat",
                        d[0], d[1], d[2], d[3], d[22], d[20], d[21]);
                for (int i = 4; i < 20; i++) logLine(log, " %lu", d[i]);
                logLine(log, "\nbad lengths %lu last %08lx gapdisp %04lx power %04lx\n", d[23], d[24], d[25], d[26]);
                logLine(log, "button queue full %lu\n", d[43]);
                logLine(log, "records %lu bad %lu, frames old 0:%lu 1:%lu 2:%lu 3-4:%lu 5-6:%lu 7-10:%lu 11-20:%lu 21+:%lu\n",
                        d[44], d[45], d[32], d[33], d[34], d[35], d[36], d[37], d[38], d[39]);
            }
            if (log) fclose(log);
        }
    }
    return 0;
}
