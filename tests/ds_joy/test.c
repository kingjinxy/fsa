// Runs the console's side of the exchange (src/game/tu_803006E8.cpp, with its status checks)
// against the DS client's link core. usage: tests/ds_joy/run.sh
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "joy.h"

static Joy j;
// The host's GBAWrite/GBARead: bytes in wire order; the returned status is taken before the client reacts.
static uint8_t put(const void *bytes) {
    uint32_t w;
    memcpy(&w, bytes, 4);
    uint8_t s = joy_status(&j);
    joy_write(&j, w);
    return s;
}
static uint8_t get(void *bytes) {
    uint8_t s = joy_status(&j);
    uint32_t w = joy_read(&j);
    memcpy(bytes, &w, 4);
    return s;
}
#define BE(x) ((const uint8_t[4]){ (x) >> 24 & 0xFF, (x) >> 16 & 0xFF, (x) >> 8 & 0xFF, (x) & 0xFF })

static unsigned crc_host(unsigned data) {  // fn_803006E8, as written in the game
    unsigned crc = 0;
    #define BIT(b) do { crc <<= 1; if (b) { if (crc & 0x100) crc ^= 0xCC; else crc += 1; } else if (crc & 0x100) crc ^= 0xCD; } while (0)
    for (unsigned m = 0x80; m; m >>= 1) BIT(data & m);
    data >>= 8;
    for (unsigned m = 0x80; m; m >>= 1) BIT(data & m);
    for (int i = 0; i < 8; i++) BIT(0);
    return crc & 0xFF;
}

static void handshake(const uint8_t *expect_packet) {
    uint8_t b[4], packet[0x20];
    joy_reset(&j);
    assert(joy_status(&j) == 0x28);
    get(b);
    assert(!memcmp(b, "G4SE", 4));
    assert(joy_status(&j) == 0x20);
    put("G4SE");
    assert(joy_status(&j) == 0x30);
    assert((put(BE(0x04000000u)) & 0x30) == 0x30);
    for (int i = 0; i < 0x20; i += 4) {
        assert(joy_status(&j) == 0x38);
        assert((get(packet + i) & 0x30) == 0x30);
    }
    assert(!memcmp(packet, expect_packet, 0x20));
}

static void tick(uint32_t t) {
    uint8_t echo[4];
    assert(joy_status(&j) == 0x30);
    assert((put(BE(t)) & 0x30) == 0x30);
    assert(joy_status(&j) == 0x38);
    get(echo);
    assert(!memcmp(echo, BE(t), 4));
}

// One frame: a record of the given size select out, the key word back (host byte order).
static uint32_t frame(unsigned size_select, uint8_t kind) {
    static const int words[4] = { 0x1A, 0x18, 0x10, 0x0C };
    uint8_t b[4];
    for (int i = 0; i < words[size_select]; i++) {
        uint8_t w[4] = { i, i + 1, i + 2, i ? i + 3 : (int)(kind << 4 | size_select) };
        assert((put(w) & ~2) == 0x30);
    }
    const uint32_t *r = joy_record(&j);
    assert(r[0] >> 28 == kind && ((const uint8_t *)&r[words[size_select] - 1])[0] == words[size_select] - 1);
    assert((get(b) & 0x30) == 0x30);
    return (uint32_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3];
}

int main(void) {
    uint8_t boot_tick[4] = { 0x12, 0x34, 0x56, 0x78 };
    joy_init(&j, "G4SE", 2, boot_tick);
    // the packet the host compares against: booted, port, initialised, boot tick
    uint8_t packet[0x20] = { 1, 2, 0, 1, 0x12, 0x34, 0x56, 0x78 };
    handshake(packet);
    tick(0xF00DCAFE);

    // every key and flag combination, checked the way pollInputs does
    for (unsigned keys = 0; keys < 0x400; keys++) {
        joy_set_input(&j, keys, keys & 1, 1 + keys % 3);
        uint32_t k = frame(keys % 4, 5);
        assert((k & 0xFF) == crc_host((k >> 16 & 0xFF) | (k & 0xFF00)));
        assert((k >> 16 & 0xFF) == (keys & 0xFF) && (k >> 8 & 3) == keys >> 8);
        assert((k >> 15 & 1) == (keys & 1) && k >> 24 == 1 + keys % 3);
    }
    assert(j.records == 0x400);

    // host packet sync: the client keeps its own cartridge byte and code
    uint8_t out[0x20], back[0x20], b[4];
    for (int i = 0; i < 0x20; i++) out[i] = 0x40 + i;
    assert((put(BE(0x02000000u)) & 0x30) == 0x30);
    for (int i = 0; i < 0x20; i += 4) assert((put(out + i) & 0x30) == 0x30);
    for (int i = 0; i < 0x20; i += 4) {
        assert(joy_status(&j) & 8);
        get(back + i);
    }
    out[2] = 0;
    memset(out + 0xC, 0, 4);
    assert(!memcmp(back, out, 0x20) && !memcmp(j.packet, out, 0x20));
    frame(3, 14);

    // command 3 and a wrong game code drop the link; a reset recovers
    put(BE(0x03000000u));
    assert(joy_status(&j) == 0);
    joy_reset(&j);
    get(b);
    put("G4SJ");
    assert(joy_status(&j) == 0);
    handshake(out);  // the synced packet survives
    puts("ds_joy: PASS");
    return 0;
}
