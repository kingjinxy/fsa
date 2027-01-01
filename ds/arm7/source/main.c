// The DS program's ARM7 half: find the Wii's beacon, join it, answer its command frames with the buttons and
// what the GBA program has to say, and pass on what the Wii sends that program. From tests/ds_wireless, whose
// notes say how the radio behaves. Uses calico's wireless driver directly; its own manager has no local mode.
#include <calico.h>
#include <nds.h>
#include <string.h>
#include "shared.h"
#include "events.h"

void soundInit(const volatile Shared* sh);
void soundPower(bool on);

static volatile Shared* s_st;
static WlanBssDesc s_wii;
// The Wii wants a 32-byte SSID of the beacon's game ID and stream code.
static u8 s_nin_ssid[32];
static volatile bool s_found, s_idle;
static volatile u32 s_vblank;

// calico marks the association request "short preamble" only if bits 1 and 2 of W_PREAMBLE both
// read back set. On the DS tested it reads 3, so the bit is never sent and the Wii refuses with
// status 19. Wrapped with the linker (--wrap, see the Makefile) to set it regardless.
NetBuf* __real__mwlMgmtMakeAssocReq(const void* target, bool fake_cck_rates);
NetBuf* __wrap__mwlMgmtMakeAssocReq(const void* target, bool fake_cck_rates) {
    NetBuf* p = __real__mwlMgmtMakeAssocReq(target, fake_cck_rates);
    if (p) {
        WlanAssocReqHdr* hdr = (WlanAssocReqHdr*)((u8*)netbufGet(p) + sizeof(WlanMacHdr));
        hdr->capabilities |= 1U << 5;
    }
    return p;
}

static void fail(unsigned code) {
    s_st->fail_state = s_st->state;
    s_st->fail_code = code;
    s_st->fails++;
    mwlDevStop();
    s_idle = true;
}

// Multiplayer. The hardware sends whatever is in the reply buffer when a command arrives, so the
// reply to one command is written when the previous one is handled.
#define REPLY 30
static u16 s_lastSeq;
static bool s_haveSeq;
static u32 s_cmds;

// Called by our copy of calico's receive code (calico/mwl_rx.c), on the driver's thread.
void fsaMpCmd(const void* body, unsigned len, unsigned rssi);

static u16 s_aid;
static Events s_ev;
static u32 s_heardAt; // the frame the last command arrived
static u16 s_session; // tells the Wii whether this is still the program it was talking to

static void queueReply(void) {
    static struct {
        MwlDataTxHdr hw;
        WlanMacHdr mac;
        u8 data[REPLY];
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
    f.data[0] = (REPLY - 2) / 2; // halfwords that follow
    f.data[1] = 0x81; // ... on port 1
    f.data[2] = 'F';
    f.data[3] = 'P';
    f.data[4] = s_lastSeq;
    f.data[5] = s_lastSeq >> 8;
    evPack(&s_ev, s_heardAt, &f.data[6]);
    u32 in = s_st->in;
    f.data[26] = in;
    f.data[27] = in >> 8;
    f.data[28] = s_session;
    f.data[29] = s_session >> 8;
    f.hw.mpdu_len = sizeof f.mac + REPLY + 4;

    // The two buffers calico's local-guest layout leaves for replies. Write the one not in use.
    unsigned dst = (MWL_REG(W_TXBUF_REPLY2) & 0xfff) * 2 == 0x234 ? 0 : 0x234;
    vu16* ram = (vu16*)(MWL_MAC_RAM_ADDR + dst);
    const u16* src = (const u16*)&f;
    for (unsigned i = 0; i < (sizeof f + 1) / 2; i++) ram[i] = src[i];
    MWL_REG(W_TX_RETRYLIMIT) = 0x0707;
    MWL_REG(W_TXBUF_REPLY1) = 0x8000 | dst / 2;
}

// Pieces of what the Wii sends the GBA program: channel, bytes, where they go (2), session, 0, the bytes and one
// more if they are odd. The Wii repeats them until our replies say they are in.
static void takeStream(const u8* p, unsigned len) {
    for (unsigned n; len >= 6 && p[0]; p += n, len -= n) {
        n = 6 + ((p[1] + 1) & ~1);
        if (n > len) return;
        if (p[0] != s_aid || p[4] != (u8)s_session) continue;
        u32 in = s_st->in, have = (u16)(in - (p[2] | p[3] << 8)), count = p[1];
        if (have >= count || in + count - have - s_st->out > RING) continue;
        for (; have < count; have++, in++) s_st->ring[in % RING] = p[6 + have];
        s_st->in = in;
    }
}

void fsaMpCmd(const void* body, unsigned len, unsigned rssi) {
    const u8* p = body;
    for (unsigned i = 0; i + 8 <= len; i++) {
        // Another DS's download passes here too, and our program is in it.
        if (memcmp(p + i, "FSAW", 4) || s_aid < 1 || s_aid > 15 || i + 8 + s_aid >= len || p[i + 8] != 'C') continue;
        evAck(&s_ev, p[i + 8 + s_aid]);
        s_lastSeq = p[i + 4] | p[i + 5] << 8;
        s_haveSeq = true;
        s_heardAt = s_vblank;
        s_st->rssi = rssi;
        s_cmds++;
        if (i + 24 < len) takeStream(p + i + 24, len - i - 24);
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
    if (extra->nin && wlanDecode32(extra->nin->game_id) == WII_GAME_ID) {
        s_wii = *bss;
        memcpy(s_nin_ssid, &extra->nin->game_id, 4);
        memcpy(s_nin_ssid + 4, &extra->nin->stream_code, 2);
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
    s_st->state = ST_AUTH;
    if (!mwlMlmeAuthenticate(1000)) fail(0);
}

static void onAuthEnd(unsigned status) {
    if (status) { fail(status); return; }
    s_st->state = ST_ASSOC;
    if (!mwlMlmeAssociate(2000, false)) fail(0);
}

static void onAssocEnd(unsigned status) {
    if (status) {
        fail(status);
        return;
    }
    MWL_REG(W_AID_LOW) = s_aid & 0xf;
    MWL_REG(W_AID_FULL) = s_aid;
    s_haveSeq = false;
    s_lastSeq = 0;
    // calico turns on the receive ring's "gap", which dswifi disables as unreliable.
    MWL_REG(W_RXBUF_GAP) = 0;
    MWL_REG(W_RXBUF_GAPDISP) = 0;
    memset(&s_ev, 0, sizeof s_ev);
    MWL_REG(W_TXBUF_REPLY1) = 0;
    queueReply();
    s_st->state = ST_LINKED;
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
    s_st->state = ST_SCAN;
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
        soundPower(false);
        mwlDevStop();
        mwlDevShutdown();
        pmPowerOff(POWCNT_WL_MITSUMI);
    } else if (event == PmEvent_OnWakeup) {
        soundPower(true);
        radioOn();
        if (s_st->state == ST_LINKED) s_found = true; // the same Wii first, then a scan
        s_st->state = ST_SCAN;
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

    // The ARM9 sends where the shared block is, as an offset into main RAM.
    static Mailbox mb;
    static u32 slot[1];
    mailboxPrepare(&mb, slot, 1);
    pxiSetMailbox(PxiChannel_User0, &mb);
    s_st = (volatile Shared*)(MM_MAINRAM + mailboxRecv(&mb));
    soundInit(s_st);

    if (!wirelessInit()) s_st->state = ST_NO_CALIB;
    else {
        static PmEventCookie cookie;
        pmAddEventHandler(&cookie, onPower, NULL);
        startScan();
    }

    u32 wait = 0, quiet = 0, heard = 0, answered = 0;
    u16 answer = 1 << 12;
    s_session = tickGetCount() | 1; // the user's hands made it random
    while (pmMainLoop()) {
        threadWaitForVBlank();
        s_vblank++;
        if (s_st->state == ST_LINKED) {
            // The driver's thread queues replies too, so no switching to it in here.
            ArmIrqState irq = armIrqLockByPsr();
            u8 made = s_ev.made;
            u16 keys = ~REG_KEYINPUT & 0x3ff;
            evSample(&s_ev, keys | answer, s_vblank);
            for (; answered != s_st->answers_in; answered++) { // each of them, in order: the game waits for some
                u16 next = s_st->answers[answered % ANSWERS];
                evSample(&s_ev, keys | next, s_vblank);
                if (s_ev.last != (keys | next)) break; // the queue is full
                answer = next;
            }
            if (s_haveSeq && s_ev.made != made) queueReply(); // without waiting for a command
            armIrqUnlockByPsr(irq);
        }
        // The receive side can freeze while still linked (cause unknown): after 3 s without a command,
        // restart the radio and join again. A transfer in progress carries on.
        if (s_st->state != ST_LINKED || s_cmds != heard) quiet = 0;
        else if (++quiet >= 180) {
            fail(99);
            s_st->state = ST_SCAN;
        }
        heard = s_cmds;
        if (s_st->state != ST_LINKED && s_idle && ++wait >= 30) {
            wait = 0;
            s_idle = false;
            if (s_found) {
                s_found = false;
                s_st->state = ST_JOIN;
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
