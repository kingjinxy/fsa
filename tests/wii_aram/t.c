// The ARAM stand-in in Dolphin: addresses, round trips, the game's cache calls, queue order.
#include <ogc/system.h>
#include <ogc/consol.h>
#include <ogc/cache.h>
#include <stdio.h>
#include <string.h>
#include <wii/ar_shim.h>

static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad++; } } while (0)
static u8 src[0x10000] ATTRIBUTE_ALIGN(32), dst[0x10000] ATTRIBUTE_ALIGN(32);
static u32 stack[4], block;
static ARQRequest req[4];
static u32 order[4];
static int done;

static void cb(u32 r) { order[done++] = (ARQRequest *)r - req; }
static void chain(u32 r) { // posts from inside a callback: must queue, not recurse
	cb(r);
	ARQPostRequest(&req[1], 0, ARQ_TYPE_MRAM_TO_ARAM, ARQ_PRIORITY_LOW, (u32)src, block, 32, cb);
	ARQPostRequest(&req[2], 0, ARQ_TYPE_MRAM_TO_ARAM, ARQ_PRIORITY_HIGH, (u32)src, block, 32, cb);
	CHECK(done == 1);
}

int main(void) {
	SYS_STDIO_Report(true);
	CHECK(ARInit(stack, 4) == 0x4000 && ARGetSize() == 0x1000000);
	u32 first = ARAlloc(0x600000);
	block = ARAlloc(sizeof src);
	CHECK(first >= 0x10000000 && first < 0x14000000 && block == first + 0x600000); // MEM2, physical
	CHECK(stack[0] == 0x600000 && stack[1] == sizeof src);
	CHECK((u32)SYS_GetArena2Hi() <= ((first - 0x4000) | 0x80000000)); // libogc can't hand it out again

	for (u32 i = 0; i < sizeof src; i++) src[i] = i * 7;
	ARQPostRequest(&req[0], 0, ARQ_TYPE_MRAM_TO_ARAM, ARQ_PRIORITY_HIGH, (u32)src, block, sizeof src, cb);
	CHECK(done == 1);
	// what the DSP sees: memory, read around the cache
	CHECK(memcmp((void *)(block | 0xC0000000), src, sizeof src) == 0);

	memset(dst, 0, sizeof dst);
	DCInvalidateRange(dst, sizeof dst); // JKRAramPiece::startDMA
	ARQPostRequest(&req[0], 0, ARQ_TYPE_ARAM_TO_MRAM, ARQ_PRIORITY_HIGH, block, (u32)dst, sizeof dst, cb);
	DCInvalidateRange(dst, sizeof dst); // JKRAramPiece::doneDMA
	CHECK(memcmp(dst, src, sizeof dst) == 0);

	done = 0;
	ARQPostRequest(&req[0], 0, ARQ_TYPE_MRAM_TO_ARAM, ARQ_PRIORITY_LOW, (u32)src, block, 32, chain);
	CHECK(done == 3 && order[0] == 0 && order[1] == 2 && order[2] == 1); // high goes first

	printf("RESULT %d failures\n", bad);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
