// Link test, DS side: find the Wii's beacon, authenticate, associate, answer its command frames.
// Uses calico's wireless driver directly; calico's own manager has no local mode yet.
#include <calico.h>
#include <nds.h>
#include <string.h>
#include "status.h"
#include "events.h"
#include "records.h"

static volatile Status* s_st;
static volatile Stream* s_log;
static volatile Update* s_up;
extern volatile u32 fsaRxFrames, fsaAllocWaits, fsaRxType, fsaCmdFrames, fsaBadRx, fsaBadHdr; // calico/mwl_rx.c
unsigned fsaRxWrcsr(void);
static WlanBssDesc s_wii;
// The Wii wants a 32-byte SSID of the beacon's game ID and stream code.
static u8 s_nin_ssid[32];
static volatile bool s_found, s_idle;
static volatile u32 s_vblank;

static void addEvent(unsigned state, bool failed, unsigned code) {
    volatile Event* e = &s_st->events[s_st->nevents % EVENTS];
    e->vblank = s_vblank;
    e->state = state;
    e->failed = failed;
    e->code = code;
    s_st->nevents++;
}

// Counts interrupts before calico's handler acknowledges them (--wrap, see the Makefile).
static volatile u32 s_irqs[3];
void __real__mwlIrqHandler(void);
__attribute__((target("arm"))) void __wrap__mwlIrqHandler(void) {
    unsigned f = MWL_REG(W_IE) & MWL_REG(W_IF);
    if (f & W_IRQ_RX_START) s_irqs[0]++;
    if (f & W_IRQ_RX_END) s_irqs[1]++;
    if (f & W_IRQ_TX_START) s_irqs[2]++;
    __real__mwlIrqHandler();
}

// The radio's statistics are 8-bit and clear when read, so add them up every frame.
static void readStats(void) {
    for (unsigned i = 0; i < 3; i++) s_st->diag[i] = s_irqs[i];
    s_st->diag[3] = fsaCmdFrames;
    s_st->diag[23] = fsaBadRx;
    s_st->diag[24] = fsaBadHdr;
    for (unsigned i = 0; i < 8; i++) {
        unsigned v = MWL_REG(0x1b0 + 2 * i);
        s_st->diag[4 + 2 * i] += v & 0xff;
        s_st->diag[5 + 2 * i] += v >> 8;
    }
    unsigned c = MWL_REG(W_RX_COUNT);
    s_st->diag[20] += c & 0xff;
    s_st->diag[21] += c >> 8;
    s_st->diag[22] = MWL_REG(W_POWERSTATE);
}

static void setState(unsigned state) {
    s_st->state = state;
    addEvent(state, false, 0);
}

// calico marks the association request "short preamble" only if bits 1 and 2 of W_PREAMBLE both
// read back set. On the DS tested it reads 3, so the bit is never sent and the Wii refuses with
// status 19. Wrapped with the linker (--wrap, see the Makefile) to set it regardless.
NetBuf* __real__mwlMgmtMakeAssocReq(const void* target, bool fake_cck_rates);
NetBuf* __wrap__mwlMgmtMakeAssocReq(const void* target, bool fake_cck_rates) {
    NetBuf* p = __real__mwlMgmtMakeAssocReq(target, fake_cck_rates);
    if (p) {
        WlanAssocReqHdr* hdr = (WlanAssocReqHdr*)((u8*)netbufGet(p) + sizeof(WlanMacHdr));
        hdr->capabilities |= 1U << 5;
        s_st->assoc_caps = hdr->capabilities;
    }
    return p;
}

static void fail(unsigned code) {
    s_st->fail_state = s_st->state;
    s_st->fail_code = code;
    s_st->fails++;
    addEvent(s_st->state, true, code);
    mwlDevStop();
    s_idle = true;
}

// Multiplayer. The hardware sends whatever is in the reply buffer when a command arrives, so the
// reply to one command is written when the previous one is handled.
#define REPLY_SHORT 12                 // log or update request, and the last record taken
#define REPLY_DATA (8 + EV_PACKED)     // button changes, and the last record taken
static u16 s_lastSeq;
static bool s_haveSeq;

// Called by our copy of calico's receive code (calico/mwl_rx.c), on the driver's thread.
void fsaMpCmd(const void* body, unsigned len, unsigned rssi);

static u16 s_aid;
static u16 s_want; // how much of the log the Wii has
static Events s_ev;
static u32 s_heardAt; // the frame the last command arrived
static u8 s_recLast;  // the last screen record taken

static void queueReply(void) {
    static struct {
        MwlDataTxHdr hw;
        WlanMacHdr mac;
        u8 data[REPLY_DATA];
    } f;
    // Nothing waiting while the buffer is rewritten: a command arriving now gets no data, not half a reply.
    MWL_REG(W_TXBUF_REPLY1) = 0;
    memset(&f, 0, sizeof f);
    f.hw.service_rate = 20; // 2 Mbit
    f.mac.fc.value = 0x0118; // data + CF-Ack, to the host
    memcpy(f.mac.rx_addr, s_wii.bssid, 6);
    memcpy(f.mac.tx_addr, mwlGetCalibData()->mac_addr, 6);
    static const u8 reply_addr[6] = { 0x03, 0x09, 0xbf, 0x00, 0x00, 0x10 };
    memcpy(f.mac.xtra_addr, reply_addr, 6);
    f.data[1] = 0x81; // ... on port 1
    f.data[2] = 'F';
    f.data[3] = 'R';
    bool updating = s_up->req && !(s_up->seen && s_up->got >= s_up->total);
    if (updating) f.data[3] = 'U'; // asks for the update instead of sending log
    f.data[4] = s_lastSeq;
    f.data[5] = s_lastSeq >> 8;
    for (unsigned k = 0; k < 4; k++) // log text from where the Wii is; zeros past the end
        f.data[6 + k] = updating ? s_up->got >> (8 * k)
                      : s_want + k < s_log->len ? s_log->text[s_want + k] : 0;
    unsigned size = REPLY_SHORT;
    if (!updating && evPack(&s_ev, s_heardAt, &f.data[6])) f.data[3] = 'K', size = REPLY_DATA; // not log
    if (size == REPLY_DATA) f.data[26] = s_recLast;
    else f.data[10] = s_recLast;
    f.data[0] = (size - 2) / 2; // halfwords that follow
    f.hw.mpdu_len = sizeof f.mac + size + 4;

    // The two buffers calico's local-guest layout leaves for replies. Write the one not in use.
    unsigned dst = (MWL_REG(W_TXBUF_REPLY2) & 0xfff) * 2 == 0x234 ? 0 : 0x234;
    vu16* ram = (vu16*)(MWL_MAC_RAM_ADDR + dst);
    const u16* src = (const u16*)&f;
    for (unsigned i = 0; i < (sizeof f + 1) / 2; i++) ram[i] = src[i];
    MWL_REG(W_TX_RETRYLIMIT) = 0x0707;
    MWL_REG(W_TXBUF_REPLY1) = 0x8000 | dst / 2;
    s_st->replies++;
}

static u32 get32(const u8* p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

// A piece of the update: "UP", total, CRC, offset, length, bytes.
static void takeChunk(const u8* p, unsigned len) {
    if (!s_up->req || len < 16 || p[0] != 'U' || p[1] != 'P') return;
    u32 total = get32(p + 2), crc = get32(p + 6), off = get32(p + 10), n = p[14] | p[15] << 8;
    if (!s_up->seen || total != s_up->total || crc != s_up->crc) { // first piece, or another file
        s_up->total = total <= UPDATE_MAX ? total : 0;
        s_up->crc = crc;
        s_up->got = 0;
        s_up->seen = 1;
    }
    if (off != s_up->got || 16 + n > len || off + n > s_up->total) return;
    for (u32 k = 0; k < n; k++) s_up->data[off + k] = p[16 + k];
    s_up->got = off + n;
}

// Screen records: 'R', how many, their size, 0, then number, age and contents for each.
static void takeRecords(const u8* p, unsigned len) {
    static const u8 upTo[8] = { 0, 1, 2, 4, 6, 10, 20, 255 };
    if (len < 4 || p[0] != 'R' || p[2] > REC_SIZE) return;
    unsigned size = p[2];
    for (unsigned i = 0; i < p[1] && 4 + (i + 1) * (2 + size) <= len; i++) {
        const u8* q = p + 4 + i * (2 + size);
        if (!evTake(&s_recLast, q[0])) continue; // already had it
        unsigned b = 0;
        while (q[1] > upTo[b]) b++;
        s_st->diag[32 + b]++; // how many frames old on arrival
        s_st->diag[44]++;
        for (int k = 0; k < size; k++)
            if (q[2 + k] != recByte(q[0], k)) { s_st->diag[45]++; break; }
    }
}

void fsaMpCmd(const void* body, unsigned len, unsigned rssi) {
    const u8* p = body;
    for (unsigned i = 0; i + 8 <= len; i++) {
        if (memcmp(p + i, "FSAW", 4)) continue;
        // The game's command for several DSes. Another DS's download passes here too, and our program is in it.
        // It has 'B' and then, for each DS, the last button change taken.
        bool shared = s_aid >= 1 && s_aid <= 15 && i + 8 + s_aid < len && p[i + 8] == 'B';
        u16 seq = p[i + 4] | p[i + 5] << 8;
        s_want = p[i + 6] | p[i + 7] << 8;
        s_st->sent = s_want;
        s_st->reply1 = MWL_REG(W_TXBUF_REPLY1);
        s_st->reply2 = MWL_REG(W_TXBUF_REPLY2);
        if (i + 10 <= len && p[i + 8] == 'A') {
            evAck(&s_ev, p[i + 9]);
            takeRecords(p + i + 10, len - i - 10);
        }
        if (shared) evAck(&s_ev, p[i + 8 + s_aid]);
        // A resend: the hardware has used up the reply, so queue it again.
        if (s_haveSeq && seq == s_lastSeq) { queueReply(); return; }
        if (s_haveSeq) {
            s_st->lost += (u16)(seq - s_lastSeq - 1);
        }
        s_lastSeq = seq;
        s_haveSeq = true;
        s_heardAt = s_vblank;
        s_st->rssi = rssi;
        s_st->cmds++;
        takeChunk(p + i + 8, len - i - 8);
        queueReply();
        return;
    }
}

// calico drops the ID the host assigns; multiplayer needs it in two registers, and our commands use it.
void __real__mwlMlmeHandleAssocResp(NetBuf* packet);
void __wrap__mwlMlmeHandleAssocResp(NetBuf* packet) {
    const WlanAssocRespHdr* hdr = netbufGet(packet);
    s_aid = hdr->aid & 0x3fff;
    __real__mwlMlmeHandleAssocResp(packet);
}

static void onBssInfo(WlanBssDesc* bss, WlanBssExtra* extra) {
    s_st->beacons++;
    if (!extra->nin) return;
    s_st->nin_beacons++;
    s_st->game_id = wlanDecode32(extra->nin->game_id);
    s_st->channel = bss->channel;
    if (s_st->game_id == WII_GAME_ID) {
        s_wii = *bss;
        memcpy(s_nin_ssid, &extra->nin->game_id, 4);
        memcpy(s_nin_ssid + 4, &extra->nin->stream_code, 2);
        s_st->caps = bss->ieee_caps;
        s_found = true;
    }
}

static u32 onScanEnd(void) {
    mwlDevStop();
    s_idle = true;
    return 0;
}

static void onJoinEnd(bool ok) {
    if (!ok) { fail(0); return; }
    setState(ST_AUTH);
    if (!mwlMlmeAuthenticate(1000)) fail(0);
}

static void onAuthEnd(unsigned status) {
    if (status) { fail(status); return; }
    setState(ST_ASSOC);
    if (!mwlMlmeAssociate(2000, false)) fail(0);
}

static void onAssocEnd(unsigned status) {
    if (status) {
        fail(status);
        return;
    }
    MWL_REG(W_AID_LOW) = s_aid & 0xf;
    MWL_REG(W_AID_FULL) = s_aid;
    s_st->aid = s_aid;
    s_haveSeq = false;
    s_lastSeq = 0;
    // calico turns on the receive ring's "gap", which dswifi disables as unreliable.
    s_st->diag[25] = MWL_REG(W_RXBUF_GAPDISP);
    MWL_REG(W_RXBUF_GAP) = 0;
    MWL_REG(W_RXBUF_GAPDISP) = 0;
    memset(&s_ev, 0, sizeof s_ev);
    s_recLast = 0;
    MWL_REG(W_TXBUF_REPLY1) = 0;
    queueReply();
    setState(ST_LINKED);
}

static void onStateLost(MwlStatus new_class, unsigned reason) {
    (void)new_class;
    fail(reason);
}

static void onData(NetBuf* packet) {
    netbufFree(packet);
}

// calico's packet buffers are set up by its wireless manager, which isn't running here.
void _netbufPrvInitPools(void* start, const u16* tx_counts, const u16* rx_counts);

static void initPacketBuffers(void) {
    static u8 mem[12 * 1024] __attribute__((aligned(32)));
    // How many buffers of 128, 256, 512, 1024 and 2048 bytes (under 9 KB with headers).
    static const u16 tx[5] = { 4, 4, 2, 0, 0 }, rx[5] = { 4, 4, 2, 1, 1 };
    _netbufPrvInitPools(mem, tx, rx);
}

static void radioOn(void) {
    pmPowerOn(POWCNT_WL_MITSUMI);
    REG_EXMEMCNT2 = 0x30;
    mwlDevWakeUp();
    mwlDevReset();
}

static bool wirelessInit(void) {
    if (!mwlCalibLoad()) return false;
    initPacketBuffers();
    if (systemIsTwlMode()) gpioSetWlModule(GpioWlModule_Mitsumi);
    radioOn();
    mwlDevSetMode(MwlMode_LocalGuest);

    MwlMlmeCallbacks* cb = mwlMlmeGetCallbacks();
    cb->onBssInfo = onBssInfo;
    cb->onScanEnd = onScanEnd;
    cb->onJoinEnd = onJoinEnd;
    cb->onAuthEnd = onAuthEnd;
    cb->onAssocEnd = onAssocEnd;
    cb->onStateLost = onStateLost;
    cb->maData = onData;
    return true;
}

static void startScan(void) {
    WlanBssScanFilter filter = { .channel_mask = UINT32_MAX };
    memset(filter.target_bssid, 0xff, 6);
    setState(ST_SCAN);
    s_st->scans++;
    s_idle = false;
    // 250 ms a channel: the Wii's beacon comes every 200 ms.
    if (!mwlMlmeScan(&filter, 250)) fail(0);
}

// Lid closed: leave the Wii and turn the radio off. Opened: join again. Called by pmMainLoop.
static void onPower(void* user, PmEvent event) {
    if (event == PmEvent_OnSleep) {
        // Say goodbye, or a short sleep ends with the Wii dropping the new link for the old one's silence.
        if (s_st->state == ST_LINKED && mwlMlmeDeauthenticate())
            for (int i = 0; i < 100 && !s_idle; i++) threadSleep(1000); // onStateLost: it is sent
        mwlDevStop();
        mwlDevShutdown();
        pmPowerOff(POWCNT_WL_MITSUMI);
    } else if (event == PmEvent_OnWakeup) {
        radioOn();
        if (s_st->state == ST_LINKED) s_found = true; // the same Wii first, then a scan
        setState(ST_SCAN);
        s_idle = true;
    }
}

int main(void) {
    envReadNvramSettings();
    keypadStartExtServer();
    lcdSetIrqMask(DISPSTAT_IE_ALL, DISPSTAT_IE_VBLANK);
    irqEnable(IRQ_VBLANK);
    rtcInit();
    rtcSyncTime();
    pmInit();
    blkInit();
    touchInit();
    touchStartServer(80, MAIN_THREAD_PRIO);

    // The ARM9 sends where its status block is, as an offset into main RAM.
    static Mailbox mb;
    static u32 slot[3];
    mailboxPrepare(&mb, slot, 3);
    pxiSetMailbox(PxiChannel_User0, &mb);
    s_st = (volatile Status*)(MM_MAINRAM + mailboxRecv(&mb));
    s_log = (volatile Stream*)(MM_MAINRAM + mailboxRecv(&mb));
    s_up = (volatile Update*)(MM_MAINRAM + mailboxRecv(&mb));

    if (!wirelessInit()) setState(ST_NO_CALIB);
    else {
        static PmEventCookie cookie;
        pmAddEventHandler(&cookie, onPower, NULL);
        startScan();
    }

    u32 wait = 0, quiet = 0, heard = 0, rnd = 1;
    u16 fake = 0;
    while (pmMainLoop()) {
        threadWaitForVBlank();
        s_vblank++;
        readStats();
        if (s_st->state != ST_LINKED) rnd = 1;
        else {
            // Made-up presses: new buttons on average every 8th frame.
            rnd ^= rnd << 13, rnd ^= rnd >> 17, rnd ^= rnd << 5;
            if (!(rnd & 7)) fake = rnd >> 8 & 0x3ff;
            // The driver's thread queues replies too, so no switching to it in here.
            ArmIrqState irq = armIrqLockByPsr();
            u8 made = s_ev.made;
            evSample(&s_ev, s_up->manual ? ~REG_KEYINPUT & 0x3ff : fake, s_vblank);
            if (s_haveSeq && s_ev.made != made) queueReply(); // without waiting for a command
            armIrqUnlockByPsr(irq);
        }
        s_st->diag[41] = s_ev.made; // wraps at 256
        s_st->diag[42] = s_ev.acked;
        s_st->diag[43] = s_ev.dropped;
        s_st->diag[26] = MWL_REG(W_POWER_TX);
        // The receive side can freeze while still linked (cause unknown): after 3 s without a command,
        // restart the radio and join again. A transfer in progress carries on.
        if (s_st->state != ST_LINKED || s_st->cmds != heard) quiet = 0;
        else if (++quiet >= 180) {
            fail(99);
            s_st->state = ST_SCAN;
        }
        heard = s_st->cmds;
        s_st->rx_type = fsaRxType;
        s_st->rx_frames = fsaRxFrames;
        s_st->alloc_waits = fsaAllocWaits;
        s_st->readcsr = MWL_REG(W_RXBUF_READCSR);
        s_st->wrcsr = fsaRxWrcsr();
        s_st->ie = MWL_REG(W_IE);
        s_st->iflags = MWL_REG(W_IF);
        s_st->rxcnt = MWL_REG(W_RXCNT);
        if (s_st->state != ST_LINKED && s_idle && ++wait >= 30) {
            wait = 0;
            s_idle = false;
            if (s_found) {
                s_found = false;
                memcpy((void*)s_st->bssid, s_wii.bssid, 6);
                s_st->state = ST_JOIN;
                addEvent(ST_JOIN, false, 0);
                memcpy(s_wii.ssid, s_nin_ssid, sizeof s_nin_ssid);
                s_wii.ssid_len = sizeof s_nin_ssid;
                if (!mwlMlmeJoin(&s_wii, 2000)) fail(0);
            } else {
                startScan();
            }
        }
    }
    return 0;
}
