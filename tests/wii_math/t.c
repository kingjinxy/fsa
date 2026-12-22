// Compares the port's math, pad and display-list code with the originals in main.dol (USA),
// loaded at their own addresses, on random inputs. Outputs are compared bit for bit.
#include <gccore.h>
#include <ogc/cache.h>
#include <ogc/gu.h>
#include <ogc/machine/processor.h>
#include <stdio.h>
#include <string.h>

#define XSTR_(x) #x
#define XSTR(x) XSTR_(x)
extern const u8 _binary_main_dol_start[];
void PSVECNormalize(const guVector *, guVector *);
f32 PSVECMag(const guVector *);
f32 PSVECDistance(const guVector *, const guVector *);
void C_VECReflect(const guVector *, const guVector *, guVector *);
void PSMTXMultVecArraySR(const Mtx, const guVector *, guVector *, u32);
u16 GXGetNumXfbLines(u16, f32);
void PADClampCircle(PADStatus *);
void C_MTXLightOrtho(Mtx, f32, f32, f32, f32, f32, f32, f32, f32);

// Jumps to `target` with the original's small-data bases; arguments and results pass through.
u32 target;
void tramp(void);
asm(".text\n.globl tramp\ntramp:\n"
    "stwu 1,-32(1); mflr 0; stw 0,36(1); stw 2,8(1); stw 13,12(1)\n"
    "lis 12,target@ha; lwz 12,target@l(12); mtctr 12\n"
    "lis 2,(" XSTR(ORIG_R2) ")@h; ori 2,2,(" XSTR(ORIG_R2) ")@l\n"
    "lis 13,(" XSTR(ORIG_R13) ")@h; ori 13,13,(" XSTR(ORIG_R13) ")@l\n"
    "bctrl\n"
    "lwz 2,8(1); lwz 13,12(1); lwz 0,36(1); mtlr 0; addi 1,1,32; blr\n");
#define ORIG(fn, addr) (target = (addr), (__typeof__(&fn))(void *)tramp)

static u32 seed = 0x12345678;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static f32 rf(void) { // random sign and mantissa, exponent 2^-10..2^10
	union { u32 u; f32 f; } v = { (rnd() & 0x807FFFFF) | (117 + rnd() % 21) << 23 };
	return v.f;
}
static void rvec(guVector *v, int n) { for (int i = 0; i < n * 3; i++) ((f32 *)v)[i] = rf(); }
static void rmtx(Mtx m) { for (int i = 0; i < 12; i++) ((f32 *)m)[i] = rf(); }

// Display-list builder. Types as in dolphin/gd.h; the original's current list pointer is at 0x8053A760.
typedef struct { u8 *begin; s32 length; u8 *pos, *end; } GDL;
typedef struct { u32 attr, type; } VtxDesc;
extern GDL *__GDCurrentDL;
void GDInitGDLObj(GDL *, u8 *, s32);
void GDPadCurr32(void);
void GDSetArray(u32, const void *, u8);
void GDSetArrayRaw(u32, u32, u8);
void GDSetVtxDescv(VtxDesc *);
static u8 dl[2][512] ATTRIBUTE_ALIGN(32);
static GDL list[2];
// Both lists start `at` bytes in, over the same garbage.
static void gd_reset(u32 at) {
	for (int k = 0; k < 2; k++) {
		for (int i = 0; i < 512; i++) dl[k][i] = i * 7 + at;
		list[k] = (GDL){ dl[k], 512, dl[k] + at, dl[k] + 512 };
	}
	*(GDL **)0x8053A760 = &list[0];
	__GDCurrentDL = &list[1];
}
static int gd_differs(void) {
	return memcmp(dl[0], dl[1], 512) != 0 || list[0].pos - dl[0] != list[1].pos - dl[1];
}
#define GDCHECK(name, setup, orig, ours)                                 \
	do {                                                             \
		u32 bad = 0;                                             \
		for (int i = 0; i < N / 10; i++) {                       \
			setup;                                           \
			u32 level = IRQ_Disable();                       \
			orig;                                            \
			IRQ_Restore(level);                              \
			ours;                                            \
			bad += gd_differs();                             \
		}                                                        \
		printf("%-20s %u of %u differ\n", name, bad, N / 10);    \
		total += bad;                                            \
	} while (0)

#define N 100000
static void dump(const void *a, const void *b, u32 n) { // bytes of the last iteration
	for (u32 i = 0; i < n && i < 48; i++) printf("differ byte %u: %02x %02x\n", i, ((const u8 *)a)[i], ((const u8 *)b)[i]);
}
static void report(const char *name, u32 bad) { printf("%-20s %u of %u differ\n", name, bad, N); }
// Runs `orig` then `ours` on outputs a and b, starting from the same bytes, IRQs off.
#define CHECK(name, a, b, setup, orig, ours)                             \
	do {                                                             \
		u32 bad = 0;                                             \
		for (int i = 0; i < N; i++) {                            \
			setup;                                           \
			memcpy(&b, &a, sizeof a);                        \
			u32 level = IRQ_Disable();                       \
			orig;                                            \
			IRQ_Restore(level);                              \
			ours;                                            \
			bad += memcmp(&a, &b, sizeof a) != 0;            \
		}                                                        \
		report(name, bad);                                       \
		if (bad) dump(&a, &b, sizeof a);                        \
		total += bad;                                            \
	} while (0)

int main(void)
{
	SYS_STDIO_Report(true);
	const u32 *h = (const u32 *)_binary_main_dol_start;
	memset((void *)h[54], 0, h[55]);
	DCFlushRange((void *)h[54], h[55]);
	for (int i = 0; i < 18; i++) {
		if (!h[36 + i]) continue;
		memcpy((void *)h[18 + i], _binary_main_dol_start + h[i], h[36 + i]);
		DCFlushRange((void *)h[18 + i], h[36 + i]);
		ICInvalidateRange((void *)h[18 + i], h[36 + i]);
	}

	static guVector in[2][8], a[8], b[8];
	static Mtx m, ma, mb;
	static Mtx44 pa, pb;
	static f32 sa, sb, f[8];
	static PADStatus qa[4], qb[4];
	static u16 la, lb, hgt;
	u32 total = 0, n = 1;

	CHECK("PSVECNormalize", a, b, rvec(a, 1),
	      ORIG(PSVECNormalize, 0x8004704C)(a, a), PSVECNormalize(b, b));
	CHECK("PSVECMag", sa, sb, rvec(in[0], 1),
	      sa = ORIG(PSVECMag, 0x80047090)(in[0]), sb = PSVECMag(in[0]));
	CHECK("PSVECCrossProduct", a, b, (rvec(in[0], 1), rvec(in[1], 1)),
	      ORIG(ps_guVecCross, 0x800470F4)(in[0], in[1], a), ps_guVecCross(in[0], in[1], b));
	CHECK("C_VECReflect", a, b, (rvec(in[0], 1), rvec(in[1], 1)),
	      ORIG(C_VECReflect, 0x80047130)(in[0], in[1], a), C_VECReflect(in[0], in[1], b));
	CHECK("PSVECDistance", sa, sb, (rvec(in[0], 1), rvec(in[1], 1)),
	      sa = ORIG(PSVECDistance, 0x80047204)(in[0], in[1]), sb = PSVECDistance(in[0], in[1]));
	CHECK("PSMTXMultVec", a, b, (rmtx(m), rvec(a, 1)), // in place
	      ORIG(ps_guVecMultiply, 0x80046E84)(m, a, a), ps_guVecMultiply(m, b, b));
	CHECK("PSMTXMultVecSR", a, b, (rmtx(m), rvec(a, 1)),
	      ORIG(ps_guVecMultiplySR, 0x80046ED8)(m, a, a), ps_guVecMultiplySR(m, b, b));
	CHECK("PSMTXMultVecArraySR", a, b, (rmtx(m), rvec(in[0], 8), n = 2 + rnd() % 7), /* the SDK routine needs at least 2 */
	      ORIG(PSMTXMultVecArraySR, 0x80046F2C)(m, in[0], a, n), PSMTXMultVecArraySR(m, in[0], b, n));
	CHECK("C_MTXOrtho", pa, pb, for (int k = 0; k < 6; k++) f[k] = rf(),
	      ORIG(guOrtho, 0x80046FB4)(pa, f[0], f[1], f[2], f[3], f[4], f[5]),
	      guOrtho(pb, f[0], f[1], f[2], f[3], f[4], f[5]));
	CHECK("C_MTXLightOrtho", ma, mb, for (int k = 0; k < 8; k++) f[k] = rf(),
	      ORIG(C_MTXLightOrtho, 0x80046DFC)(ma, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]),
	      C_MTXLightOrtho(mb, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]));
	CHECK("PADClampCircle", qa, qb,
	      for (int k = 0; k < (int)sizeof qa; k++) ((u8 *)qa)[k] = rnd();
	      for (int k = 0; k < 4; k++) qa[k].err = (rnd() & 7) ? 0 : -1,
	      ORIG(PADClampCircle, 0x8004DA2C)(qa), PADClampCircle(qb));
	CHECK("GXGetNumXfbLines", la, lb, (hgt = 2 + rnd() % 527, sa = 1.0f + (rnd() % 1000) / 1000.0f),
	      la = ORIG(GXGetNumXfbLines, 0x8005C7E0)(hgt, sa), lb = GXGetNumXfbLines(hgt, sa));

	static VtxDesc desc[16];
	static u32 attr, data, stride;
	GDCHECK("GDPadCurr32", gd_reset(rnd() % 256), ORIG(GDPadCurr32, 0x800710DC)(), GDPadCurr32());
	GDCHECK("GDSetArray", (gd_reset(rnd() % 256), attr = (rnd() & 7) ? 9 + rnd() % 16 : 25, data = 0x80000000 + rnd() % 0x1800000, stride = rnd()),
		ORIG(GDSetArray, 0x80071800)(attr, (void *)data, stride), GDSetArray(attr, (void *)data, stride));
	GDCHECK("GDSetArrayRaw", (gd_reset(rnd() % 256), attr = (rnd() & 7) ? 9 + rnd() % 16 : 25, data = rnd(), stride = rnd()),
		ORIG(GDSetArrayRaw, 0x80071A0C)(attr, data, stride), GDSetArrayRaw(attr, data, stride));
	GDCHECK("GDSetVtxDescv",
		({ gd_reset(rnd() % 256); int c = rnd() % 15; for (int k = 0; k < c; k++) desc[k] = (VtxDesc){ rnd() % 26, rnd() % 4 }; desc[c].attr = 0xFF; }),
		ORIG(GDSetVtxDescv, 0x80071204)(desc), GDSetVtxDescv(desc));
	GDCHECK("GDInitGDLObj", (gd_reset(0), data = rnd() % 256, stride = rnd() % 256),
		({ ORIG(GDInitGDLObj, 0x80071098)(&list[0], dl[0] + data, stride); list[0].begin -= dl[0] - dl[1]; list[0].end -= dl[0] - dl[1]; }),
		({ GDInitGDLObj(&list[1], dl[1] + data, stride);
		   if (list[0].begin != list[1].begin || list[0].end != list[1].end || list[0].length != list[1].length) bad++; }));

	printf("RESULT %u differences\n", total);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
