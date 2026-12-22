/* ARAM and its copy queue (Dolphin ar.h, arq.h) as a 16 MiB block of MEM2.
   "ARAM addresses" are the block's physical addresses: the Wii's DSP reads samples from
   physical memory, so the addresses the sound code gives it work unchanged. */
#pragma once
#include <gctypes.h>

typedef struct ARQRequest { /* the SDK's layout */
    struct ARQRequest *next;
    u32 owner, type, priority, source, dest, length;
    void (*callback)(u32 request);
} ARQRequest;
#define ARQ_TYPE_MRAM_TO_ARAM 0
#define ARQ_TYPE_ARAM_TO_MRAM 1
#define ARQ_PRIORITY_LOW 0
#define ARQ_PRIORITY_HIGH 1
#define ARAM_SIZE 0x1000000u /* the GameCube's 16 MiB */
#define ARAM_BASE 0x4000u    /* the first 16 KiB are the OS's */

u32 ARInit(u32 *stackIndex, u32 entries);
u32 ARAlloc(u32 length);
u32 ARGetSize(void);
void ARQInit(void);
void ARQPostRequest(ARQRequest *r, u32 owner, u32 type, u32 priority, u32 source, u32 dest, u32 length,
                    void (*callback)(u32 request));
