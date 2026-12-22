/* See include/wii/ar_shim.h. A copy runs as soon as it is posted, on the posting thread; its
   callback runs with interrupts off, as the SDK's runs in the DMA interrupt. */
#include <string.h>
#include <ogc/cache.h>
#include <ogc/irq.h>
#include <ogc/system.h>
#include "wii/ar_shim.h"

static u8 *aram; /* cached pointer to the block */
static u32 next_free, *stack_index;

u32 ARInit(u32 *stackIndex, u32 entries) {
    (void)entries;
    if (!aram) {
        aram = (u8 *)(((u32)SYS_GetArena2Hi() - ARAM_SIZE) & ~31u);
        SYS_SetArena2Hi(aram);
        next_free = ARAM_BASE;
        stack_index = stackIndex;
    }
    return ARAM_BASE;
}

u32 ARGetSize(void) { return ARAM_SIZE; }

static u32 physical(const void *p) { return (u32)p & 0x3FFFFFFF; }
static u8 *cached(u32 phys) { return (u8 *)(phys | 0x80000000); }

u32 ARAlloc(u32 length) {
    u32 level = IRQ_Disable();
    u32 at = next_free;
    next_free += length;
    *stack_index++ = length;
    IRQ_Restore(level);
    return physical(aram) + at;
}

static ARQRequest *head[2], *tail[2];
static int copying;

static void copy(const ARQRequest *r) {
    int to_aram = r->type == ARQ_TYPE_MRAM_TO_ARAM;
    u8 *ar = cached(to_aram ? r->dest : r->source);
    u8 *mram = (u8 *)(to_aram ? r->source : r->dest);
    if (to_aram) {
        memcpy(ar, mram, r->length);
        DCFlushRange(ar, r->length); /* for the DSP */
    } else {
        DCInvalidateRange(ar, r->length); /* clean lines only: every write here was flushed */
        memcpy(mram, ar, r->length);
        /* The caller invalidates the destination after a DMA; write the copy out so it survives. */
        DCFlushRange(mram, r->length);
    }
}

void ARQInit(void) {}

void ARQPostRequest(ARQRequest *r, u32 owner, u32 type, u32 priority, u32 source, u32 dest, u32 length,
                    void (*callback)(u32 request)) {
    *r = (ARQRequest){NULL, owner, type, priority, source, dest, length, callback};
    u32 level = IRQ_Disable();
    int p = priority == ARQ_PRIORITY_HIGH;
    if (head[p]) tail[p]->next = r;
    else head[p] = r;
    tail[p] = r;
    if (copying) { /* posted by a callback or another thread: the running loop takes it */
        IRQ_Restore(level);
        return;
    }
    copying = 1;
    while (head[1] || head[0]) {
        p = head[1] != NULL;
        ARQRequest *q = head[p];
        head[p] = q->next;
        IRQ_Restore(level);
        copy(q);
        level = IRQ_Disable();
        if (q->callback) q->callback((u32)q);
    }
    copying = 0;
    IRQ_Restore(level);
}
