// The other direction: a screen record from the Wii every frame. Each command carries the oldest
// unacknowledged ones, the DS takes the new ones in order and each reply says which was the last.
#include <stdint.h>

#define REC_SIZE 104 // the game's largest record
// The most packed records take: 4 of the largest. A command holds about 510 bytes in all.
#define REC_PACKED (4 + 4 * (2 + REC_SIZE))
#define RECQ 64 // a power of two that divides 256

typedef struct {
    uint32_t when[RECQ]; // the Wii frame each was made
    uint8_t made, acked;
    uint32_t stalled;    // frames the queue was full
} Records;

static inline uint8_t recByte(uint8_t number, int k) { return number * 7 + k; } // test contents

static inline void recMake(Records* r, uint32_t now) {
    if ((uint8_t)(r->made - r->acked) >= RECQ) { r->stalled++; return; }
    uint8_t n = r->made + 1;
    r->when[n % RECQ] = now;
    r->made = n;
}

// 'R', how many, their size, 0, then number, age in frames and contents for each. Returns the length,
// which is even for an even size. window * (2 + size) must fit in REC_PACKED - 4.
static inline int recPack(const Records* r, uint32_t now, uint8_t* out, int window, int size) {
    int count = (uint8_t)(r->made - r->acked), len = 4;
    if (count > window) count = window;
    out[0] = 'R';
    out[1] = count;
    out[2] = size;
    out[3] = 0;
    for (int i = 0; i < count; i++) {
        uint8_t n = r->acked + 1 + i;
        uint32_t age = now - r->when[n % RECQ];
        out[len++] = n;
        out[len++] = age > 255 ? 255 : age;
        for (int k = 0; k < size; k++) out[len++] = recByte(n, k);
    }
    return len;
}

static inline void recAck(Records* r, uint8_t ack) {
    if ((uint8_t)(ack - r->acked) <= (uint8_t)(r->made - r->acked)) r->acked = ack;
}
