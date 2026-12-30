// Host check of events.h with lost replies and commands: cc -o /tmp/t test_events.c && /tmp/t
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "ds/common/events.h"
#include "ds/common/records.h"

int main(void) {
    static Events e;
    static uint16_t sent[20000], got[20000];
    int nsent = 0, ngot = 0;
    uint8_t last = 0, reply[EV_PACKED];
    uint16_t keys = 0;
    srand(1);
    for (uint32_t t = 0; t < 100000; t++) {
        if (t < 90000 && rand() % 12 == 0) keys = rand() & 0x3ff;
        uint8_t before = e.made;
        evSample(&e, keys, t);
        if (e.made != before) sent[nsent++] = e.keys[e.made % EVQ];
        if (rand() % 100 < 30) continue;                // the command is lost
        evAck(&e, last);
        int count = evPack(&e, t, reply);
        if (rand() % 100 >= 20) // the reply arrives
            for (int k = 0; k < count; k++)
                if (evTake(&last, reply[0] + k)) got[ngot++] = reply[2 + 3 * k] | reply[3 + 3 * k] << 8;
    }
    assert(nsent > 1000 && ngot == nsent);
    for (int i = 0; i < nsent; i++) assert(got[i] == sent[i]);
    printf("ok: %d changes in order, %u frames with a full queue\n", nsent, e.dropped);

    static Records r;
    static uint8_t cmd[REC_PACKED];
    uint8_t taken = 0;
    uint32_t ntaken = 0, nmade = 0;
    for (uint32_t t = 0; t < 100000; t++) {
        uint8_t was = r.made;
        if (t < 90000) recMake(&r, t);
        nmade += r.made != was;
        int window = t / 1200 % 2 ? 8 : 4, size = window == 8 ? 48 : REC_SIZE; // as the Wii alternates them
        assert(recPack(&r, t, cmd, window, size) <= REC_PACKED);
        if (rand() % 100 >= 30) // the command arrives
            for (int i = 0; i < cmd[1]; i++) {
                const uint8_t* q = cmd + 4 + i * (2 + cmd[2]);
                if (!evTake(&taken, q[0])) continue;
                for (int k = 0; k < cmd[2]; k++) assert(q[2 + k] == recByte(q[0], k));
                ntaken++;
            }
        if (rand() % 100 >= 30) recAck(&r, taken); // the reply arrives
    }
    assert(nmade > 80000 && ntaken == nmade);
    printf("ok: %u records in order, %u frames with a full queue\n", ntaken, r.stalled);
}
