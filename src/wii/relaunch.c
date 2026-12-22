#include <stdio.h>
#include <string.h>
#include <ogc/cache.h>
#include <ogc/irq.h>
#include <ogc/ios.h>
#include <ogc/system.h>
#include "wii/sdk_shim.h"
#include "wii/relaunch.h"

/* A reset keeps MEM1 0x80700000-0x8070001F (the game's save region, OSSetSaveRegion).
   The words after it hold the relaunch state; no DOL section reaches there. */
#define STATE ((volatile u32 *)0x80700020)
#define MAGIC 0x52454C32 /* "REL2" */
enum { S_MAGIC, S_CODE, S_BASE, S_SIZE };

/* Copies a DOL (r3) over its own load addresses, clears its bss, flushes the caches and
   jumps to its entry. Position independent, no calls, no globals: it runs from MEM2 while
   MEM1, which holds the running program, is overwritten. DOL header: off[18], addr[18],
   size[18], bss addr/size, entry. */
extern const u32 relaunch_stub[], relaunch_stub_end[];
__asm__(
    ".text\n.balign 32\n.globl relaunch_stub\nrelaunch_stub:\n"
    "  mfmsr 0\n  rlwinm 0,0,0,17,15\n  mtmsr 0\n"           /* EE off */
    "  li 10,18\n  mr 7,3\n  addi 8,3,72\n  addi 9,3,144\n"
    "1: lwz 11,0(9)\n  cmpwi 11,0\n  beq 5f\n"
    "  lwz 12,0(7)\n  add 12,12,3\n  lwz 5,0(8)\n"
    "  mr 4,5\n  addi 12,12,-4\n  addi 5,5,-4\n"
    "  srwi 6,11,2\n  mtctr 6\n"
    "2: lwzu 6,4(12)\n  stwu 6,4(5)\n  bdnz 2b\n"
    "  add 11,11,4\n  rlwinm 4,4,0,0,26\n"                   /* flush [dst, dst+size) */
    "3: dcbst 0,4\n  sync\n  icbi 0,4\n  addi 4,4,32\n  cmplw 4,11\n  blt 3b\n"
    "5: addi 7,7,4\n  addi 8,8,4\n  addi 9,9,4\n  subic. 10,10,1\n  bne 1b\n"
    "  lwz 4,216(3)\n  lwz 11,220(3)\n  cmpwi 11,0\n  beq 7f\n"  /* bss */
    "  li 6,0\n  addi 12,4,-4\n  addi 10,11,3\n  srwi 10,10,2\n  mtctr 10\n"
    "6: stwu 6,4(12)\n  bdnz 6b\n"
    "  add 11,11,4\n  rlwinm 4,4,0,0,26\n"
    "8: dcbst 0,4\n  sync\n  icbi 0,4\n  addi 4,4,32\n  cmplw 4,11\n  blt 8b\n"
    "7: sync\n  isync\n  lwz 0,224(3)\n  mtctr 0\n  bctr\n"
    ".globl relaunch_stub_end\nrelaunch_stub_end:\n  nop\n");

static u8 *base; /* stub, then the DOL */
static u32 size; /* bytes from base */
#define STUB_BYTES (((u32)relaunch_stub_end - (u32)relaunch_stub + 31) & ~31u)

static void relaunch(u32 code) {
    STATE[S_MAGIC] = MAGIC; STATE[S_CODE] = code;
    STATE[S_BASE] = (u32)base; STATE[S_SIZE] = size;
    DCFlushRange((void *)STATE, 16);
    __IOS_ShutdownSubsystems();
    IRQ_Disable();
    ((void (*)(const void *))base)(base + STUB_BYTES);
}

/* The image and stub stay out of the heap, and are in memory for the CPU to execute. */
static void install(void) {
    SYS_SetArena2Hi(base);
    DCFlushRange(base, size);
    ICInvalidateRange(base, size);
    OSRestartHook = relaunch;
}

/* Takes a copy of the DOL image; the program must stay valid for the stub's whole run. */
void OSRelaunchFromMemory(const void *dol, u32 n) {
    size = STUB_BYTES + n;
    base = (u8 *)(((u32)SYS_GetArena2Hi() - size) & ~31u);
    if ((u32)base < (u32)SYS_GetArena2Lo()) return;
    memcpy(base, relaunch_stub, STUB_BYTES);
    memcpy(base + STUB_BYTES, dol, n);
    install();
}

void OSRelaunchInit(const char *path) {
    extern struct __argv *__system_argv;
    if (STATE[S_MAGIC] == MAGIC) { /* we are the relaunched program: the image is still there */
        base = (u8 *)STATE[S_BASE]; size = STATE[S_SIZE];
        OSBootResetCode = STATE[S_CODE];
        STATE[S_MAGIC] = 0;
        install();
        return;
    }
    if (!path && __system_argv && __system_argv->argc > 0) path = __system_argv->argv[0];
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return;
    fseek(f, 0, SEEK_END);
    u32 n = ftell(f);
    rewind(f);
    u8 *buf = (u8 *)(((u32)SYS_GetArena2Hi() - STUB_BYTES - n) & ~31u);
    if ((u32)buf < (u32)SYS_GetArena2Lo() || fread(buf + STUB_BYTES, 1, n, f) != n) {
        fclose(f);
        return;
    }
    fclose(f);
    size = STUB_BYTES + n;
    base = buf;
    memcpy(base, relaunch_stub, STUB_BYTES);
    install();
}
