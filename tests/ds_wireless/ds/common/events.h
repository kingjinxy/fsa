// Button changes from the DS to the Wii over a link that drops frames. The DS numbers each change and
// puts the unacknowledged ones, oldest first, in every reply; the Wii takes the new ones in order and each
// command says which was the last. A tap shorter than a gap still arrives.
#include <stdint.h>

#define EVQ 32 // a power of two that divides 256, the numbers' range
#define EV_PER_REPLY 6
#define EV_PACKED (2 + 3 * EV_PER_REPLY)

typedef struct {
    uint16_t keys[EVQ];
    uint32_t when[EVQ]; // the DS frame the change was seen
    uint16_t last;      // the newest queued state
    uint8_t made, acked;
    uint32_t dropped;   // frames a change found the queue full (it is retried)
} Events;

// Once a DS frame.
static inline void evSample(Events* e, uint16_t keys, uint32_t now) {
    if (keys == e->last) return;
    if ((uint8_t)(e->made - e->acked) >= EVQ) { e->dropped++; return; }
    uint8_t n = e->made + 1;
    e->keys[n % EVQ] = keys;
    e->when[n % EVQ] = now;
    e->last = keys;
    e->made = n;
}

// For a reply: the first number, how many, then keys and age for each. Returns how many. The age is in DS
// frames from the change to heard, the frame the last command arrived, so it is negative for a change
// since then. The Wii adds the commands it has sent since that one.
static inline int evPack(const Events* e, uint32_t heard, uint8_t out[EV_PACKED]) {
    int count = (uint8_t)(e->made - e->acked);
    if (count > EV_PER_REPLY) count = EV_PER_REPLY;
    if (!count) return 0;
    out[0] = e->acked + 1;
    out[1] = count;
    for (int k = 0; k < count; k++) {
        uint8_t n = e->acked + 1 + k;
        int32_t age = heard - e->when[n % EVQ];
        out[2 + 3 * k] = e->keys[n % EVQ];
        out[3 + 3 * k] = e->keys[n % EVQ] >> 8;
        out[4 + 3 * k] = (int8_t)(age > 127 ? 127 : age < -128 ? -128 : age);
    }
    return count;
}

static inline void evAck(Events* e, uint8_t ack) {
    if ((uint8_t)(ack - e->acked) <= (uint8_t)(e->made - e->acked)) e->acked = ack;
}

// The Wii's side: is this the next change? last is what to acknowledge.
static inline int evTake(uint8_t* last, uint8_t number) {
    if (number != (uint8_t)(*last + 1)) return 0;
    *last = number;
    return 1;
}
