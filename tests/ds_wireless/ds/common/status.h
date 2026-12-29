// Written by the ARM7, shown by the ARM9. A multiple of 32 bytes (ARM9 cache lines).
#include <stdint.h>

enum { ST_SCAN, ST_JOIN, ST_AUTH, ST_ASSOC, ST_LINKED, ST_NO_CALIB };

#define EVENTS 32

// A state change or failure, so the ARM9 can log ones that come and go between its frames.
typedef struct {
    uint32_t vblank;
    uint8_t  state, failed;
    uint16_t code;
} Event;

typedef struct {
    uint32_t state, scans, beacons, nin_beacons;
    uint32_t game_id, channel;    // last Nintendo beacon seen
    uint32_t fail_state, fail_code, fails;
    uint32_t cmds, replies, lost; // command frames seen, replies queued, numbers skipped
    uint8_t  bssid[6];
    uint16_t aid, rssi;           // our ID on the Wii; signal of the last command (calico's scale)
    uint16_t caps, assoc_caps, reply1, reply2; // reply1/2: the reply buffer registers at the last command
    // Receive path, to see why commands stop arriving.
    uint16_t rx_type, readcsr, wrcsr, ie, iflags, rxcnt, sent; // sent: log bytes the Wii has
    uint32_t rx_frames, alloc_waits;
    uint8_t  pad[8];
    // Where commands get lost. 0-2: RX start, RX end, TX start interrupts (a reply is a TX);
    // 3: command frames calico read; 4-19: the radio's receive statistics (0x1b0-0x1bf, per byte);
    // 20, 21: W_RX_COUNT's bytes; 22: W_POWERSTATE;
    // 23, 24: bad receive lengths, and the last one;
    // 25: W_RXBUF_GAPDISP as calico left it; 26: W_POWER_TX now; 32-35: commands seen in each radio
    // setting; 36-39: commands missed; 40: the setting in use.
    uint32_t diag[48];
    uint32_t nevents;             // total; event i is in events[i % EVENTS]
    uint8_t  pad2[28];
    Event    events[EVENTS];
} Status;
_Static_assert(sizeof(Status) % 32 == 0, "cache lines");

// The log text, written by the ARM9 and sent to the Wii a few bytes a reply by the ARM7.
#define STREAM_SIZE 32768
typedef struct {
    uint32_t len;
    uint8_t  pad[28];
    char     text[STREAM_SIZE];
} Stream;

// A new .nds from the Wii. The ARM9 sets req; the ARM7 fills in the rest, asking for the byte at got.
#define UPDATE_MAX (512 * 1024)
typedef struct {
    uint32_t req;
    uint32_t manual;                // Y: real buttons; 0: the ARM7 makes up presses
    uint32_t pad0[6];               // the ARM7's fields start on their own cache line
    uint32_t total, crc, got, seen; // seen: the Wii has answered (total 0: it has no file)
    uint32_t pad1[4];
    uint8_t  data[UPDATE_MAX];
} Update;

// The game ID the Wii test puts in its beacon (the Download Station's, as wii-ds-rom-sender does).
#define WII_GAME_ID 0x00400120
