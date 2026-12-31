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
// OP_BOOT: 4 bytes of length (little-endian) and the GBA program.
#define OP_BOOT 0xFE
#define OP_READ 0xFF

// The game ID in the Wii's beacon (the Download Station's, as wii-ds-rom-sender does).
#define WII_GAME_ID 0x00400120
