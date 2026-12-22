// Runs the original THPVideoDecode (main.dol, loaded at its own addresses) and ours on the
// same frames and compares the output bytes. Linked at 0x80A00000, above the original.
#include <gccore.h>
#include <ogc/cache.h>
#include <ogc/machine/processor.h>
#include <stdio.h>
#include <string.h>

#define XSTR_(x) #x
#define XSTR(x) XSTR_(x)
#define ORIG_THPInit 0x8042B148u
#define ORIG_THPVideoDecode 0x8042DA54u
#define YSIZE (608 * 448)
#define CSIZE (304 * 224)

extern const u8 _binary_main_dol_start[], _binary_chunk_bin_start[];
int THPInit(void);
int THPVideoDecode(void *file, void *y, void *u, void *v, void *work);
u32 PPCMfhid2(void) { u32 v; asm volatile("mfspr %0,920" : "=r"(v)); return v; }
void zero_range(void *p, u32 n) asm("DCZeroRange");
void zero_range(void *p, u32 n) { for (u32 a = (u32)p, e = a + n; a < e; a += 32) asm volatile("dcbz 0,%0" : : "r"(a) : "memory"); }

// Calls fn with the original program's small-data bases.
int call_orig(u32 fn, void *a, void *b, void *c, void *d, void *e);
asm(".text\n.globl call_orig\ncall_orig:\n"
    "stwu 1,-32(1); mflr 0; stw 0,36(1); stw 2,8(1); stw 13,12(1)\n"
    "mtctr 3; mr 3,4; mr 4,5; mr 5,6; mr 6,7; mr 7,8\n"
    "lis 2,(" XSTR(ORIG_R2) ")@h; ori 2,2,(" XSTR(ORIG_R2) ")@l\n"
    "lis 13,(" XSTR(ORIG_R13) ")@h; ori 13,13,(" XSTR(ORIG_R13) ")@l\n"
    "bctrl\n"
    "lwz 2,8(1); lwz 13,12(1); lwz 0,36(1); mtlr 0; addi 1,1,32; blr\n");

static u8 out[2][YSIZE + 2 * CSIZE] ATTRIBUTE_ALIGN(32);
static u8 work[2][0x10000] ATTRIBUTE_ALIGN(32);

static void load_original(void)
{
	const u32 *h = (const u32 *)_binary_main_dol_start;
	memset((void *)h[54], 0, h[55]); // bss first: it spans the small-data sections
	DCFlushRange((void *)h[54], h[55]);
	for (int i = 0; i < 18; i++) {
		if (!h[36 + i]) continue;
		memcpy((void *)h[18 + i], _binary_main_dol_start + h[i], h[36 + i]);
		DCFlushRange((void *)h[18 + i], h[36 + i]);
		ICInvalidateRange((void *)h[18 + i], h[36 + i]);
	}
}

static int decode(int ours, const u8 *jpeg)
{
	u8 *y = out[ours], *u = y + YSIZE, *v = u + CSIZE;
	memset(y, ours ? 0x55 : 0xAA, sizeof out[0]); // differs, so unwritten bytes show up
	DCFlushRange(y, sizeof out[0]);
	u32 level = IRQ_Disable();
	int r = ours ? THPVideoDecode((void *)jpeg, y, u, v, work[1])
	             : call_orig(ORIG_THPVideoDecode, (void *)jpeg, y, u, v, work[0]);
	LCQueueWait(0);
	IRQ_Restore(level);
	DCInvalidateRange(y, sizeof out[0]);
	return r;
}

int main(void)
{
	SYS_STDIO_Report(true);
	printf("step start\n");
	load_original();
	printf("step loaded %08x src %08x movie %08x\n", *(vu32 *)ORIG_THPInit, *(const u32 *)_binary_main_dol_start, *(const u32 *)_binary_chunk_bin_start);
	LCEnable();
	printf("step lc\n");
	call_orig(ORIG_THPInit, 0, 0, 0, 0, 0);
	printf("step orig init\n");
	THPInit();

	const u8 *p = _binary_chunk_bin_start;
	u32 n = *(const u32 *)p, bad = 0;
	printf("START %u frames\n", n);
	p += 16;
	for (u32 f = 0; f < n; f++, p += *(const u32 *)p) {
		int a = decode(0, p + 16), b = decode(1, p + 16);
		if (!(f % 32)) printf("progress %u\n", f);
		u32 diff = 0, first = 0;
		for (u32 i = 0; i < sizeof out[0]; i++)
			if (out[0][i] != out[1][i] && !diff++) first = i;
		if (a || b || diff) {
			if (bad++ < 5)
				printf("frame %u: ret %d/%d, %u bytes differ, first at %u (%02x/%02x)\n",
				       f, a, b, diff, first, out[0][first], out[1][first]);
		}
	}
	printf("RESULT %u frames, %u bad\n", n, bad);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
