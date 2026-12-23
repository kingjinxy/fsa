// The GBA client's side of the link (docs/GBA_LINK_PROTOCOL.md), one call per JOY Bus command.
// A word is the 4 wire bytes read little-endian, as the GBA reads them; status is the JOYSTAT byte.
#include <stdint.h>

typedef struct {
    uint32_t trans;        // next word the host reads
    uint8_t flags, full;   // JOYSTAT bits 0x30; full = bit 0x08
    uint8_t phase, state;  // phase 0: handshake, 1: data
    uint8_t data, count, size;
    uint32_t game_code;    // the header's game code: the disc ID the host patched in
    uint8_t packet[0x20], next[0x20];
    uint32_t record[2][26];
    uint8_t fill;          // record buffer being written; the other holds the last complete one
    uint32_t records;      // complete records received
    uint32_t keyword;      // set by joy_set_input
} Joy;

// boot_tick: the word the host put at 0xC8 of the program header; port: 0-3 and up.
void joy_init(Joy *j, const char disc_id[4], uint8_t port, const uint8_t boot_tick[4]);
uint8_t joy_status(const Joy *j);
void joy_reset(Joy *j);
void joy_write(Joy *j, uint32_t word);
uint32_t joy_read(Joy *j);
// keys: GBA KEYINPUT order, 1 = pressed (libnds keysHeld() & 0x3FF). ack: 1 idle, 2 file received,
// 3 message shown.
void joy_set_input(Joy *j, unsigned keys, int flag, unsigned ack);
const uint32_t *joy_record(const Joy *j);
