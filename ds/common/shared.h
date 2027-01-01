// What the DS's two processors share. The ARM7 (radio, buttons, sound) reads it in place, the ARM9 (which
// runs the GBA program) through the uncached mirror of main RAM.
#include <stdint.h>

enum { ST_SCAN, ST_JOIN, ST_AUTH, ST_ASSOC, ST_LINKED, ST_NO_CALIB };

#define RING 0x10000 // bytes from the Wii not used yet
#define ANSWERS 16

typedef struct {
    // the ARM7's
    volatile uint32_t state, fails, fail_state, fail_code, rssi;
    volatile uint32_t in; // bytes put in the ring so far
    // the ARM9's
    volatile uint32_t out;           // bytes taken
    volatile uint32_t answers_in;    // what the GBA program tells the game: see gba.c
    volatile uint16_t answers[ANSWERS];
    volatile uint32_t sounds;        // counts the copies of the GBA's sound registers, 0x60-0x9F
    volatile uint16_t sound[0x20];
    volatile uint8_t ring[RING];
} __attribute__((aligned(32))) Shared; // whole cache lines

// The Wii sends what the game does to its GBA, in order:
// 0: reset; 1-26: that many words written, 4 bytes each; OP_READ: a word read;
// OP_BOOT: 4 bytes of length (little-endian) and the GBA program; OP_CHANGES + words: a record (12 words or more) as
// what differs from the last one: a bit for each word, lowest first, then the words whose bit is set.
#define OP_BOOT 0xFE
#define OP_READ 0xFF
#define OP_CHANGES 0x40
#define RECORD_MIN 12 // words; the game writes nothing else this long

// Takes the words of op, 1-26 or OP_CHANGES + words, byte by byte from next. last is the last record, all 0 after
// OP_BOOT, and becomes this one; what isn't a record leaves it alone. Returns how many words are in r.
static inline unsigned takeWords(unsigned op, uint32_t last[26], uint32_t r[26], uint8_t (*next)(void)) {
    unsigned n = op & 0x3F;
    uint32_t set = ~0u;
    if (n > 26) n = 26;
    if (op & OP_CHANGES) for (unsigned i = set = 0; i < n; i += 8) set |= (uint32_t)next() << i;
    for (unsigned i = 0; i < n; i++) {
        r[i] = last[i];
        if (set >> i & 1) for (unsigned k = r[i] = 0; k < 32; k += 8) r[i] |= (uint32_t)next() << k;
        if (n >= RECORD_MIN) last[i] = r[i];
    }
    return n;
}

// The game ID in the Wii's beacon (the Download Station's, as wii-ds-rom-sender does).
#define WII_GAME_ID 0x00400120
