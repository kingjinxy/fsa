// Same behaviour as the GBA program's JOY interrupt handler, including what drops the link.
#include <string.h>
#include "joy.h"

static const uint8_t record_words[4] = { 0x1A, 0x18, 0x10, 0x0C };

// Byte by byte: the Wii, which is big-endian, runs this too (src/wii/ds_gba.c).
static uint32_t word(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void store(uint8_t *p, uint32_t w) { p[0] = w, p[1] = w >> 8, p[2] = w >> 16, p[3] = w >> 24; }

static void send(Joy *j, uint32_t w) {
    j->trans = w;
    j->full = 1;
}

static void drop(Joy *j) {
    j->flags = 0;
    j->phase = j->state = 0;
}

void joy_init(Joy *j, const char disc_id[4], uint8_t port, const uint8_t boot_tick[4]) {
    memset(j, 0, sizeof *j);
    j->game_code = word((const uint8_t *)disc_id);
    j->trans = j->keyword = 1;
    // What the GBA program builds after a JOY boot: boot mode, port, cartridge byte, "booted by
    // the host" flag, boot tick. The cartridge byte and code (offset 0xC) stay 0: no GBA cartridge.
    j->packet[0] = 1;
    j->packet[1] = port;
    j->packet[3] = 1;
    memcpy(j->packet + 4, boot_tick, 4);
}

uint8_t joy_status(const Joy *j) { return j->flags | (j->full ? 0x08 : 0); }

void joy_reset(Joy *j) {
    send(j, j->game_code);
    j->flags = 0x20;
    j->phase = 0;
    j->state = 1;
    j->data = 0;
}

static int receive(Joy *j, uint32_t w) {
    if (j->phase == 0) {
        switch (j->state) {
        case 2:
            if (w != j->game_code) return 0;
            j->flags = 0x30;
            j->state = 3;
            return 1;
        case 3:
            if (w != 4) return 0;
            send(j, word(j->packet));
            j->state = 4;
            j->count = 4;
            return 1;
        case 5:  // tick: echo it
            store(j->packet + 8, w);
            send(j, w);
            j->state = 6;
            return 1;
        }
        return 0;
    }
    switch (j->data) {
    case 0: {
        j->count = 0;
        if (w == 2) { j->data = 2; return 1; }  // host packet follows
        if (w == 3) return 0;                   // host asks for a new handshake
        unsigned kind = w >> 28;
        if (kind == 0 || kind > 14) return 0;
        if (kind <= 4) return 1;
        j->size = record_words[(w >> 24) & 3];
        j->data = 5;
    }
    __attribute__((fallthrough));  // this is the record's first word
    case 5:
        j->record[j->fill][j->count++] = w;
        if (j->count == j->size) {
            j->data = 1;
            send(j, j->keyword);
            j->fill ^= 1;
            j->records++;
        }
        return 1;
    case 2:
        if (j->count > 31) return 0;
        store(j->next + j->count, w);
        j->count += 4;
        if (j->count == 32) {  // send it back, keeping our own cartridge fields
            j->next[2] = j->packet[2];
            memcpy(j->next + 0xC, j->packet + 0xC, 4);
            send(j, word(j->next));
            j->count += 4;
        }
        return 1;
    }
    return 0;
}

static int sent(Joy *j) {  // the host has read the word
    if (j->phase == 0) {
        switch (j->state) {
        case 1:
            j->state = 2;
            return 1;
        case 4:
            if (j->count < 0x20) {
                send(j, word(j->packet + j->count));
                j->count += 4;
                return 1;
            }
            if (j->packet[3]) { j->state = 5; return 1; }
            break;
        case 6:
            break;
        default:
            return 0;
        }
        j->phase = 1;
        j->data = j->state = 0;
        return 1;
    }
    if (j->data == 1) { j->data = 0; return 1; }
    if (j->data != 2 || j->count < 0x20) return 0;
    if (j->count == 0x40) {
        memcpy(j->packet, j->next, 0x20);
        j->data = 0;
    } else {
        send(j, word(j->next + j->count - 0x20));
        j->count += 4;
    }
    return 1;
}

void joy_write(Joy *j, uint32_t w) {
    if (!receive(j, w)) drop(j);
}

uint32_t joy_read(Joy *j) {
    uint32_t w = j->trans;
    j->full = 0;
    if (!sent(j)) drop(j);
    return w;
}

// The link's 8-bit check value of a 16-bit word (the host's fn_803006E8).
static uint8_t crc8(unsigned data) {
    unsigned crc = 0;
    for (int i = 0; i < 24; i++) {
        unsigned bit = i < 16 ? data & (0x80 >> (i & 7)) << (i & 8) : 0;
        crc <<= 1;
        if (bit) crc = crc & 0x100 ? crc ^ 0xCC : crc + 1;
        else if (crc & 0x100) crc ^= 0xCD;
    }
    return crc;
}

void joy_set_input(Joy *j, unsigned keys, int flag, unsigned ack) {
    keys &= 0x3FF;
    j->keyword = (uint32_t)crc8(keys | (flag & 1) << 15) << 24 | (uint32_t)(flag & 1) << 23 | keys << 8 | (ack & 0xFF);
}

const uint32_t *joy_record(const Joy *j) { return j->record[j->fill ^ 1]; }
