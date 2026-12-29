// Join test, Wii side: host a DS session and show who joins and what arrives.
// The wireless driver calls and beacon data follow FIX94/wii-ds-rom-sender (MIT, ../LICENSE.wii-ds-rom-sender).
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <fat.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../../ds/common/events.h"

static s32 wd = -1, heap;
static u8 gameinfo[0x500] ATTRIBUTE_ALIGN(32);
static volatile u32 joins, leaves, frames, ours, lastLen;
static u8 lastFrame[32], lastMac[6];

// Errors, joins and leaves. Redrawn with the status and copied to the SD card log.
static char events[8192];
static u32 beacons;
static s32 beaconResult, iosVersion;

static void error(const char* what, int code) {
    size_t n = strlen(events);
    snprintf(events + n, sizeof events - n, "%u s: %.40s = %d\n",
             (unsigned)ticks_to_secs(gettime()) % 10000, what, code);
}

#define CHECK(x) do { s32 r_ = (x); if (r_ < 0) error(#x, r_); } while (0)

static u16 beaconTime(void) { return ticks_to_microsecs(gettick()) / 64; }

static volatile u16 dsMask;            // one bit per connected DS
static u64 sentAt[256];                // by command number
static u16 wantAt[256];                // how much of the DS's log each command asked from
static char dsLog[32768];
static volatile u32 dsHave;
static volatile int dsJoined; // a new session: its log starts from nothing
// The new DS program, sent a piece per command while the DS asks for it.
#define ROM_PATH "sd:/fsa_wltest.nds"
#define CHUNK 448
static volatile u32 updWant = ~0u; // the byte the DS asks for; all ones: not updating
static u8 rom[512 * 1024];
static u32 romLen, romCrc;
static int romLoaded;
static volatile u16 seq;
static volatile u32 replies, rttSum, rttMin = ~0u, rttMax, lag;
static u32 cmds, sendErrors;

// How many commands in a row go unanswered? Each goes COPIES times, GAP_US apart, and is judged JUDGE
// commands (about 1 s) later. A run counts only once an answered command ends it, so the silence after
// the DS quits is left out.
#define COPIES 4
#define GAP_US 3000 // 4 copies then take 9 ms of the 16.7 ms frame
#define JUDGE 64
static u8 answered[256];
static const u16 upTo[] = { 1, 2, 3, 4, 6, 10, 20, 60, 0xFFFF }; // run lengths counted together
#define BUCKETS (int)(sizeof upTo / sizeof upTo[0])
static u32 runs[BUCKETS], judged, missed, longest;

// Button changes: how late each arrives, in command frames (about 16.7 ms) from the DS seeing it.
static volatile u8 evLast;
static volatile u32 late[2][BUCKETS], changes, latest;
static volatile u16 dsKeys;
static volatile u32 mostInOne;

static int bucket(u32 n) {
    int k = 0;
    while (n > upTo[k]) k++;
    return k;
}

static void judge(u16 n, int updating) {
    static u32 since, run, lastJoins;
    if (joins != lastJoins || updating) lastJoins = joins, since = run = 0;
    if (updating || since++ < JUDGE) return;
    if (!answered[(n - JUDGE) & 255]) { run++; return; }
    if (run) {
        runs[bucket(run)]++;
        if (run > longest) longest = run;
    }
    judged += run + 1;
    missed += run;
    run = 0;
}

static void* notifyThread(void* arg) {
    static u8 req[0x94] ATTRIBUTE_ALIGN(32);
    static ioctlv vec ATTRIBUTE_ALIGN(32);
    for (;;) {
        vec.data = req;
        vec.len = sizeof req;
        if (IOS_Ioctlv(wd, 0x8001, 0, 1, &vec) != 0) { usleep(100000); continue; }
        s32 code;
        u16 chan;
        memcpy(&code, req, 4);
        memcpy(&chan, req + 0xE, 2);
        if (chan && code == 0) { memcpy(lastMac, req + 8, 6); joins++; dsHave = 0; evLast = 0; dsJoined = 1; dsMask |= 1 << chan; error("join, channel", chan); }
        else if (chan && code == 1) { leaves++; dsMask &= ~(1 << chan); error("leave, channel", chan); }
        else if (code != 3) error("notification", code);
    }
    return arg;
}

static void* recvThread(void* arg) {
    static u8 buf[0x2000] ATTRIBUTE_ALIGN(32);
    static ioctlv vec ATTRIBUTE_ALIGN(32);
    for (;;) {
        vec.data = buf;
        vec.len = sizeof buf;
        s32 len = IOS_Ioctlv(wd, 0x8000, 0, 1, &vec);
        if (len <= 0) { usleep(1000); continue; }
        frames++;
        lastLen = len;
        memcpy(lastFrame, buf, sizeof lastFrame);
        for (s32 i = 0; i + 8 <= len; i++) {
            if (buf[i] != 0x81 || buf[i + 1] != 'F' || !memchr("RUKE", buf[i + 2], 4)) continue;
            u16 echo = buf[i + 3] | buf[i + 4] << 8;
            // Four bytes of the DS's log, from the place that command asked for.
            int update = buf[i + 2] == 'U';
            if (update && i + 9 <= len)
                updWant = buf[i + 5] | buf[i + 6] << 8 | buf[i + 7] << 16 | (u32)buf[i + 8] << 24;
            else updWant = ~0u;
            if ((buf[i + 2] == 'K' || buf[i + 2] == 'E') && i + 7 <= len && i + 7 + 3 * buf[i + 6] <= len && echo && (u16)(seq - echo) < 256) {
                if (buf[i + 6] > mostInOne) mostInOne = buf[i + 6];
                for (int k = 0; k < buf[i + 6]; k++) {
                    const u8* c = buf + i + 7 + 3 * k;
                    if (!evTake((u8*)&evLast, buf[i + 5] + k)) continue; // already had it
                    // Its age when the DS wrote the reply, plus the commands sent since the one it had then.
                    int frames = (s8)c[2] + (u16)(seq - echo);
                    dsKeys = c[0] | c[1] << 8;
                    late[buf[i + 2] == 'E'][bucket(frames > 1 ? frames : 1)]++;
                    if (frames > (int)latest) latest = frames;
                    changes++;
                }
            }
            if (buf[i + 2] == 'R' && echo && wantAt[echo & 255] == dsHave)
                for (int k = 0; k < 4 && buf[i + 5 + k] && dsHave < sizeof dsLog; k++) dsLog[dsHave++] = buf[i + 5 + k];
            ours++;
            if (!update && echo && (u16)(seq - echo) < 256) answered[echo & 255] = 1;
            u16 behind = seq - echo;
            if (echo && behind < 256) { // round trip: command sent to its number coming back
                u32 us = ticks_to_microsecs(gettime() - sentAt[echo & 255]);
                rttSum += us;
                if (us < rttMin) rttMin = us;
                if (us > rttMax) rttMax = us;
                lag = behind;
                replies++;
            }
            break;
        }
    }
    return arg;
}

// NCD must release the wireless driver to us and take it back afterwards.
static s32 ncdLock(void) {
    static u8 out[0x20] ATTRIBUTE_ALIGN(32);
    static ioctlv vec ATTRIBUTE_ALIGN(32);
    u32 kdOut = 0;
    s32 kd = IOS_Open("/dev/net/kd/request", 0);
    if (kd >= 0) { IOS_Ioctl(kd, 1, NULL, 0, &kdOut, 4); IOS_Close(kd); } // suspend WiiConnect24
    s32 ncd = IOS_Open("/dev/net/ncd/manage", 0);
    vec.data = out;
    vec.len = sizeof out;
    CHECK(IOS_Ioctlv(ncd, 1, 0, 1, &vec));
    IOS_Close(ncd);
    s32 rights;
    memcpy(&rights, out, 4);
    return rights;
}

static void ncdUnlock(s32 rights) {
    static u8 in[0x20] ATTRIBUTE_ALIGN(32), out[0x20] ATTRIBUTE_ALIGN(32);
    static ioctlv vec[2] ATTRIBUTE_ALIGN(32);
    s32 ncd = IOS_Open("/dev/net/ncd/manage", 0);
    memcpy(in, &rights, 4);
    vec[0].data = in;
    vec[0].len = 4;
    vec[1].data = out;
    vec[1].len = sizeof out;
    CHECK(IOS_Ioctlv(ncd, 2, 1, 1, vec));
    IOS_Close(ncd);
}

static void startHost(void) {
    wd = IOS_Open("/dev/net/wd/command", 0x10001);
    if (wd < 0) { error("open wd", wd); return; }
    u8* tmp = iosAlloc(heap, 0x1A0);

    memset(tmp, 0, 0x90);
    CHECK(IOS_IoctlvFormat(heap, wd, 0x100E, ":d", tmp, 0x90)); // get info

    memset(tmp, 0, 0x1A0);
    tmp[0xAD] = 4;    // timeout
    tmp[0xAF] = 0xC8; // beacon period 200 ms
    tmp[0xB0] = 0xF;  // max 15 nodes
    u32 maskA = 0x3007F, maskB = 0;
    memcpy(tmp + 0x180, &maskA, 4);
    memcpy(tmp + 0x184, &maskB, 4);
    CHECK(IOS_IoctlvFormat(heap, wd, 0x1004, "dd:", tmp, 0x180, tmp + 0x180, 8)); // set config

    gameinfo[0] = 1; gameinfo[2] = 1; gameinfo[3] = 8;
    gameinfo[4] = 0x20; gameinfo[5] = 1; gameinfo[6] = 0x40; // game ID (WII_GAME_ID on the DS)
    u16 tgid = gettick();
    gameinfo[8] = tgid >> 8; gameinfo[9] = tgid;
    gameinfo[0xC] = 0xF0; gameinfo[0xD] = 1; gameinfo[0xE] = 8;
    CHECK(IOS_IoctlvFormat(heap, wd, 0x1006, "hd:", beaconTime(), gameinfo, 0x80));

    gameinfo[0xA] = 0x70;
    gameinfo[0xB] = 3;
    gameinfo[0x10] = 0x20; gameinfo[0x11] = 1; gameinfo[0x12] = 0x40;
    CHECK(IOS_IoctlvFormat(heap, wd, 0x1002, "i:", 1)); // link state up
    s32 r;
    while ((r = IOS_Ioctlv(wd, 0x1003, 0, 0, NULL)) == 0) usleep(1000);
    if (r != 1) error("link state", r);
    iosFree(heap, tmp);

    // Ten beacon fragments with checksums, name and description left empty.
    u8 base[0x1E];
    memcpy(base, gameinfo, sizeof base);
    memset(gameinfo, 0, sizeof base);
    for (int i = 0; i < 10; i++) {
        u8* p = gameinfo + (i << 7);
        memcpy(p, base, sizeof base);
        if (i == 9) p[0x14] = 2;
        p[0x17] = i;
        if (i < 9) { p[0x1A] = i; p[0x1B] = 9; }
        p[0x1C] = i < 8 ? 0x62 : i == 8 ? 0x48 : 1;
        u32 sum = 0;
        for (int j = 0x1A; j < 0x80; j += 2) sum += *(u16*)(p + j);
        sum = ~(sum + sum / 0x10000);
        p[0x18] = sum >> 8;
        p[0x19] = sum;
    }

    static lwp_t a, b;
    LWP_CreateThread(&a, notifyThread, NULL, NULL, 0x4000, 0x30);
    LWP_CreateThread(&b, recvThread, NULL, NULL, 0x4000, 0x30);
}

static void sendBeacon(void) {
    static u8 time[0x20] ATTRIBUTE_ALIGN(32);
    static ioctlv vec[2] ATTRIBUTE_ALIGN(32);
    static int i;
    u16 t = beaconTime();
    memcpy(time, &t, 2);
    vec[0].data = time;
    vec[0].len = 2;
    vec[1].data = gameinfo + (i << 7);
    vec[1].len = 0x80;
    s32 r = IOS_Ioctlv(wd, 0x1006, 2, 0, vec);
    beaconResult = r;
    beacons++;
    i = (i + 1) % 10;
}

static void loadRom(void) {
    FILE* f = fopen(ROM_PATH, "rb");
    romLen = f ? fread(rom, 1, sizeof rom, f) : 0;
    if (f && fgetc(f) != EOF) romLen = 0; // too big
    if (f) fclose(f);
    u32 c = ~0u;
    for (u32 i = 0; i < romLen; i++) {
        c ^= rom[i];
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320 & -(c & 1));
    }
    romCrc = ~c;
    romLoaded = 1;
    error("update file bytes", romLen);
}

static void put32(u8* p, u32 v) {
    p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24;
}

// One command to every connected DS, as wii-ds-rom-sender sends them.
static void sendCommand(void) {
    static u8* buf;
    if (!buf) buf = iosAlloc(heap, 0x220);
    u16 n = seq + 1;
    if (!n) n = 1; // 0 means "nothing seen yet"
    memset(buf, 0, 0x220);
    static const u8 head[6] = { 5, 0x01, 'F', 'S', 'A', 'W' }; // 5 halfwords follow, port 1
    memcpy(buf, head, sizeof head);
    buf[6] = n;
    buf[7] = n >> 8;
    wantAt[n & 255] = dsHave;
    buf[8] = dsHave;
    buf[9] = dsHave >> 8;
    u32 len = 10, want = updWant;
    if (want == ~0u) {
        romLoaded = 0; // read again next time, in case the file changed
        buf[10] = 'A', buf[11] = evLast; // the last button change received
        len = 12;
    }
    else {
        if (!romLoaded) loadRom();
        u32 size = want < romLen ? romLen - want : 0;
        if (size > CHUNK) size = CHUNK;
        buf[10] = 'U', buf[11] = 'P';
        put32(buf + 12, romLen);
        put32(buf + 16, romCrc);
        put32(buf + 20, want);
        buf[24] = size, buf[25] = size >> 8;
        memcpy(buf + 26, rom + want, size);
        len = 26 + ((size + 1) & ~1);
        buf[0] = (len - 2) / 2; // halfwords that follow
    }
    buf[len] = 0x02; // trailer the sender puts on every command
    buf[0x207] = 0x1C; // largest reply, presumably (0xC until test 22); ours is up to 26 bytes
    judge(n, updWant != ~0u);
    answered[n & 255] = 0;
    buf[0x208] = dsMask >> 8;
    buf[0x209] = dsMask;
    sentAt[n & 255] = gettime();
    seq = n;
    CHECK(IOS_IoctlvFormat(heap, wd, 0x1010, "h:", beaconTime()));
    // The same number each time, so the DS counts one command however many copies arrive.
    for (int k = 0; k < (updWant != ~0u ? 1 : COPIES); k++) { // an update keeps the normal way
        if (k) usleep(GAP_US);
        if (IOS_IoctlvFormat(heap, wd, 0x1008, "dd:", buf, len + 2, buf + 0x200, 0x10)) sendErrors++;
    }
    cmds++;
}

int main(void) {
    // No IOS_ReloadIOS(21) (wii-ds-rom-sender does it): with it, this crashed at startup on a Wii.
    iosVersion = IOS_GetVersion();
    VIDEO_Init();
    PAD_Init();
    WPAD_Init();
    GXRModeObj* mode = VIDEO_GetPreferredMode(NULL);
    void* xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
    console_init(xfb, 20, 20, mode->fbWidth, mode->xfbHeight, mode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(mode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();

    heap = iosCreateHeap(0x8000);
    s32 rights = ncdLock();
    startHost();

    bool sd = fatInitDefault();
    FILE* log = sd ? fopen("sd:/fsa_wltest.log", "a") : NULL; // runs are compared: keep them all
    if (log) {
        fprintf(log, "--- new run\n");
        fclose(log);
    }
    size_t logged = 0;
    FILE* dsFile = sd ? fopen("sd:/fsa_wltest_ds.log", "w") : NULL;
    if (dsFile) fclose(dsFile);
    u32 dsWritten = 0;

    u32 frame = 0;
    for (;;) {
        PAD_ScanPads();
        WPAD_ScanPads();
        if ((PAD_ButtonsDown(0) & PAD_BUTTON_START) || SYS_ResetButtonDown() ||
            (WPAD_ButtonsDown(0) & WPAD_BUTTON_HOME)) break;
        if (wd >= 0 && frame % 12 == 0) sendBeacon(); // every 200 ms
        if (wd >= 0 && dsMask) sendCommand();
        if (++frame % 60 == 0) {
            // Averages are over the last second.
            printf("\x1b[2J\x1b[2;0H");
            printf("FSA wireless link test 23. HOME, START or RESET quits.\n\n");
            printf("IOS%d  beacons sent %u, last result %d\n\n", (int)iosVersion, beacons, (int)beaconResult);
            printf("joins %u  leaves %u  (%02x:%02x:%02x:%02x:%02x:%02x)\n", joins, leaves, lastMac[0],
                   lastMac[1], lastMac[2], lastMac[3], lastMac[4], lastMac[5]);
            u32 avg = replies ? rttSum / replies : 0, lo = replies ? rttMin : 0;
            char link[200];
            snprintf(link, sizeof link, "commands %u (errors %u) replies %u\nround trip us avg %u min %u max %u, behind %u\n"
                     "DS log %u bytes, update at %d", cmds, sendErrors, ours, avg, lo, rttMax, lag, dsHave, (int)updWant);
            printf("%s\n", link);
            char table[600];
            size_t t = snprintf(table, sizeof table,
                                "unanswered %u of %u, longest run %u\n"
                                "button changes %u, latest %u frames, most in a reply %u, keys %03x\n"
                                "frames: missed runs / changes this late without / with the early rewrite\n",
                                missed, judged, longest, changes, latest, mostInOne, dsKeys);
            for (int k = 0, lo = 1; k < BUCKETS; lo = upTo[k++] + 1) {
                char range[16];
                if (upTo[k] == 0xFFFF) snprintf(range, sizeof range, "%d+", lo);
                else if (lo == upTo[k]) snprintf(range, sizeof range, "%d", lo);
                else snprintf(range, sizeof range, "%d-%d", lo, upTo[k]);
                t += snprintf(table + t, sizeof table - t, "  %s: %u / %u / %u\n", range, runs[k], late[0][k], late[1][k]);
            }
            printf("%s", table);
            printf("frames %u, last %u bytes:\n", frames, lastLen);
            for (int i = 0; i < 24; i++) printf(" %02x", lastFrame[i]);
            size_t n = strlen(events);
            printf("SD log %s\n\n%s", log ? "on" : "OFF", events + (n > 500 ? n - 500 : 0));
            // Reopened each time so the file is complete even if the console has to be powered off.
            if (log && (log = fopen("sd:/fsa_wltest.log", "a"))) {
                for (char* c = link; *c; c++) if (*c == '\n') *c = ';';
                fprintf(log, "%sbeacons %u (%d) joins %u leaves %u %s; frames %u last %u:", events + logged,
                        beacons, (int)beaconResult, joins, leaves, link, frames, lastLen);
                for (int i = 0; i < 32; i++) fprintf(log, " %02x", lastFrame[i]);
                fprintf(log, "\n");
                if (frame % 600 == 0) fprintf(log, "missed commands:\n%s", table);
                fclose(log);
                logged = n;
            }
            if (dsJoined) {
                dsJoined = 0;
                dsWritten = 0;
                if ((dsFile = fopen("sd:/fsa_wltest_ds.log", "a"))) {
                    fputs("--- DS joined ---\n", dsFile);
                    fclose(dsFile);
                }
            }
            u32 have = dsHave;
            if (have > dsWritten && (dsFile = fopen("sd:/fsa_wltest_ds.log", "a"))) {
                fwrite(dsLog + dsWritten, 1, have - dsWritten, dsFile);
                fclose(dsFile);
                dsWritten = have;
            }
            rttSum = replies = rttMax = 0;
            rttMin = ~0u;
        }
        VIDEO_WaitVSync();
    }

    CHECK(IOS_IoctlvFormat(heap, wd, 0x1002, "i:", 0));
    IOS_Close(wd);
    ncdUnlock(rights);
    return 0;
}
