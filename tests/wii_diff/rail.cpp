// Differential test of rail movement (fn_800FE090, stepAlongRail_800FDEA0), USA G4SE01: the
// originals in main.dol against the port's GCC build of RailBase.cpp, plus the JMath sine and
// arctangent tables each builds. Inputs aim at the edges: 10 units from the point, the ends of
// the rail, the turn limit.
#include <ogc/cache.h>
#include <ogc/consol.h>
#include <ogc/system.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct { float x, y, z; } Vec;
// cls_800FE3EC: group, direction, count, current, then the point actors.
struct Rail { u8 group, dir, count, cur; u8 *points[0x31]; };
// The actor fields the two functions read (offsets as in ActorBase.h, checked against GCC's).
#define LAYER(a) (*(long *)((a) + 0x04))
#define POS(a) (*(Vec *)((a) + 0x0C))
#define PARAM(a) (*(u32 *)((a) + 0x90))
long ours_090(Rail *, const Vec *, Vec *) asm("_ZN12cls_800FE3EC11fn_800FE090EPKN9JGeometry5TVec3IfEEPS2_");
long ours_step(Rail *, Vec *, float, Vec *, long *, u16 *, long)
    asm("_ZN12cls_800FE3EC22stepAlongRail_800FDEA0EPN9JGeometry5TVec3IfEEfS3_PlPtl");
extern u8 sinTable[] asm("_ZN5JMath12sincosTable_E");
extern u8 atanTable[] asm("_ZN5JMath10atanTable_E");
extern const u8 _binary_main_dol_start[];

// Only the units' static constructors want these (two sound pools).
extern "C" void pool_ctor(void *) asm("_ZN17JASGenericMemPoolC2Ev");
extern "C" void pool_ctor(void *) {}
extern "C" void pool_dtor(void *) asm("_ZN17JASGenericMemPoolD2Ev");
extern "C" void pool_dtor(void *) {}

#define XSTR_(x) #x
#define XSTR(x) XSTR_(x)
extern "C" { u32 target; }
extern "C" void tramp(void);
asm(".text\n.globl tramp\ntramp:\n stwu 1,-32(1); mflr 0; stw 0,36(1); stw 2,8(1); stw 13,12(1)\n"
    " lis 12,target@ha; lwz 12,target@l(12); mtctr 12\n"
    " lis 2,(" XSTR(ORIG_R2) ")@h; ori 2,2,(" XSTR(ORIG_R2) ")@l\n"
    " lis 13,(" XSTR(ORIG_R13) ")@h; ori 13,13,(" XSTR(ORIG_R13) ")@l\n bctrl\n"
    " lwz 2,8(1); lwz 13,12(1); lwz 0,36(1); mtlr 0; addi 1,1,32; blr\n");
#define ORIG(fn, a) (target = (a), (__typeof__(&fn))(void *)tramp)

static void load_original(void) {
	const u32 *h = (const u32 *)_binary_main_dol_start;
	memset((void *)h[54], 0, h[55]);
	DCFlushRange((void *)h[54], h[55]);
	for (int i = 0; i < 18; i++) {
		if (!h[36 + i]) continue;
		memcpy((void *)h[18 + i], _binary_main_dol_start + h[i], h[36 + i]);
		DCFlushRange((void *)h[18 + i], h[36 + i]);
		ICInvalidateRange((void *)h[18 + i], h[36 + i]);
	}
	target = 0x80093598; // __sinit_JMATrigonometric_cpp: builds the original's tables
	((void (*)(void))(void *)tramp)();
}

static u32 seed = 0x13572468;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static float frand(float r) { return ((int)(rnd() % 20001) - 10000) * r / 10000.0f; }

static u8 actors[0x31][0x230];
static void random_rail(Rail *r) {
	memset(r, 0, sizeof *r);
	r->count = 1 + rnd() % ((rnd() & 7) ? 6 : 0x31);
	r->cur = (rnd() & 1) ? rnd() % r->count : ((rnd() & 1) ? 0 : r->count - 1); // often an end
	r->dir = rnd() & 1;
	for (int i = 0; i < r->count; i++) {
		u8 *a = actors[i];
		memset(a, 0, sizeof actors[i]);
		r->points[i] = a;
		LAYER(a) = rnd() % 3;
		POS(a).x = frand(600);
		POS(a).y = frand(600);
		POS(a).z = frand(20);
		PARAM(a) = rnd() & 7; // end behaviour (bits 0-1) and "always turn" (bit 2)
	}
}
// A position near the current point: often within a hair of the 10-unit arrival distance.
static Vec near_point(const Rail *r) {
	const Vec &p = POS(r->points[r->cur]);
	float angle = frand(3.14159265f), d;
	switch (rnd() % 4) {
	case 0: d = 10.0f + frand(0.001f); break;
	case 1: d = 10.0f; angle = (rnd() % 4) * 1.57079633f; break;
	case 2: d = frand(12); break;
	default: d = frand(300); break;
	}
	Vec v = { p.x + d * cosf(angle), p.y + d * sinf(angle), p.z };
	return v;
}

static bool same(const void *a, const void *b, u32 n) { return memcmp(a, b, n) == 0; }

#define N 200000
int main(void) {
	SYS_STDIO_Report(true);
	load_original();

	u32 sinBad = 0, atanBad = 0;
	for (u32 i = 0; i < 0x4000; i++) sinBad += sinTable[i] != ((u8 *)0x8052EBC0)[i];
	for (u32 i = 0; i < 0x1004; i++) atanBad += atanTable[i] != ((u8 *)0x80534C00)[i]; // 1025 floats
	printf("tables: sin/cos %u bytes differ, atan %u bytes differ\n", (unsigned)sinBad, (unsigned)atanBad);

	u32 bad090 = 0, badStep = 0;
	for (int i = 0; i < N; i++) {
		Rail r, ra, rb;
		random_rail(&r);
		Vec pos = near_point(&r), oa = { 1, 2, 3 }, ob = { 1, 2, 3 };
		ra = rb = r;
		long x = ORIG(ours_090, 0x800FE090)(&ra, &pos, &oa), y = ours_090(&rb, &pos, &ob);
		if (x != y || !same(&ra, &rb, sizeof r) || !same(&oa, &ob, sizeof oa)) {
			if (bad090++ < 4) printf("090 case %d: %ld/%ld cur %d/%d\n", i, x, y, ra.cur, rb.cur);
		}

		ra = rb = r;
		Vec pa = pos, pb = pos, sa = { 0, 0, 0 }, sb;
		if (rnd() % 4) { sa.x = frand(2); sa.y = frand(2); }
		sb = sa;
		float speed = frand(8);
		long la = rnd() % 3, lb = la, arg = (rnd() & 1) ? 0x200 : (long)(short)rnd();
		u16 ga = 0x1234, gb = 0x1234;
		bool useLayer = rnd() & 1;
		x = ORIG(ours_step, 0x800FDEA0)(&ra, &pa, speed, &sa, useLayer ? &la : 0, &ga, arg);
		y = ours_step(&rb, &pb, speed, &sb, useLayer ? &lb : 0, &gb, arg);
		if (x != y || !same(&ra, &rb, sizeof r) || !same(&sa, &sb, sizeof sa) || !same(&pa, &pb, sizeof pa) || la != lb || ga != gb) {
			if (badStep++ < 4)
				printf("step case %d: ret %ld/%ld step %f,%f / %f,%f angle %04x/%04x\n", i, x, y, sa.x, sa.y, sb.x, sb.y, ga, gb);
		}
	}

	// walking: each version follows its own output for 600 frames, so a small error would grow
	u32 badWalk = 0, arrivals = 0;
	for (int w = 0; w < 2000; w++) {
		Rail r, ra, rb;
		random_rail(&r);
		ra = rb = r;
		Vec pa = near_point(&r), pb = pa, sa = { 0, 0, 0 }, sb = sa;
		float speed = 1.0f + frand(1) * 0.5f;
		for (int f = 0; f < 600; f++) {
			u16 ga = 0, gb = 0;
			long x = ORIG(ours_step, 0x800FDEA0)(&ra, &pa, speed, &sa, 0, &ga, 0x200);
			long y = ours_step(&rb, &pb, speed, &sb, 0, &gb, 0x200);
			pa.x += sa.x, pa.y += sa.y;
			pb.x += sb.x, pb.y += sb.y;
			arrivals += x != 0;
			if (x != y || ga != gb || !same(&ra, &rb, sizeof r) || !same(&pa, &pb, sizeof pa)) {
				if (badWalk++ < 4) printf("walk %d diverged at frame %d\n", w, f);
				break;
			}
		}
	}
	printf("RESULT tables %u, point %u of %d, step %u of %d, walks %u of 2000 differ (%u arrivals)\n", (unsigned)(sinBad + atanBad),
	       (unsigned)bad090, N, (unsigned)badStep, N, (unsigned)badWalk, (unsigned)arrivals);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
