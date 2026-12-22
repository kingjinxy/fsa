// Differential test of the save writer (fn_803BBF08) and loader (fn_803BAEF4), USA G4SE01:
// the originals in main.dol against the port's GCC build of src/game/tu_803BACF8.cpp, on
// random saves over a fake memory card. Card, clock and resource calls go to the same
// stand-ins for both, and every call is logged and compared.
#include <ogc/cache.h>
#include <ogc/consol.h>
#include <ogc/machine/processor.h>
#include <ogc/system.h>
#include <stdio.h>
#include <string.h>

typedef unsigned long ul; // the game's u32, for the mangled names
struct CARDFileInfo { long chan, fileNo, offset, length; unsigned short iBlock; };
struct SaveFile_803B950C;
long fn_803BAEF4(CARDFileInfo *, void *, void *, ul, ul);
long fn_803BBF08(CARDFileInfo *, void *, void *, ul, ul);
extern u8 lbl_8051E2C0[], lbl_805202C0[], lbl_805222C0[], lbl_805242C0[], lbl_80526020[]; // ours
extern const u8 _binary_main_dol_start[];
#define SECTOR 0x2000
#define BODIES 0x1D4C
#define FILES 0x258

static u32 seed = 0x2468ACE1;
static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static void fill(u8 *p, u32 n) { for (u32 i = 0; i < n; i++) p[i] = rnd(); }

// ---- the fake card and the call log ----
static u8 card[0x6000], stat[0x6C];
static u32 trace[64], ntrace, failAt, calls;
static void note(u32 v) { if (ntrace < 64) trace[ntrace++] = v; }
static u32 hash(const void *p, u32 n) {
	u32 h = 2166136261u;
	for (u32 i = 0; i < n; i++) h = (h ^ ((const u8 *)p)[i]) * 16777619u;
	return h;
}
static long result(void) { return ++calls == failAt ? -5 : 0; }
extern "C" {
long CARDRead(CARDFileInfo *, void *buf, long len, long off) {
	long r = result();
	note(0x10000000 | off);
	note(len);
	if (!r) memcpy(buf, card + off, len);
	return r;
}
long CARDWrite(CARDFileInfo *, const void *buf, long len, long off) {
	long r = result();
	note(0x20000000 | off);
	note(hash(buf, len));
	if (!r) memcpy(card + off, buf, len);
	return r;
}
long CARDGetStatus(long, long, void *s) { note(0x30000000); memcpy(s, stat, sizeof stat); return 0; }
long CARDSetStatus(long, long, void *s) { note(0x40000000); note(hash(s, sizeof stat)); memcpy(stat, s, sizeof stat); return 0; }
long CARDGetSerialNo(long, u64 *serial) { note(0x50000000); *serial = 0x0123456789ABCDEFull; return 0; }
long long OSGetTime(void) { return 0; }
void OSTicksToCalendarTime(long long, int *cal) { // sec min hour mday mon year wday yday msec usec
	static const int fixed[10] = { 1, 2, 3, 27, 11, 2026, 0, 0, 0, 0 };
	memcpy(cal, fixed, sizeof fixed);
}
void game_new_file(void *, u8 *files, long n) asm("_ZN17SaveData_804AFB3011fn_803B933CEP17SaveFile_803B950Cl");
void game_new_file(void *, u8 *files, long n) { // the real one clears and sets defaults
	note(0x60000000 | n);
	memset(files + n * 0xC8, 0x11 * (n + 1), 0xC8);
}
}
static u8 banner[0x1000], icon[0x1000];
void *getMain2DResource_804030C4(ul, const char *name) {
	note(0x70000000 | name[3]);
	return strstr(name, "banner") ? banner : icon;
}
// Only the unit's static constructors want these (two sound pools).
extern "C" void pool_ctor(void *) asm("_ZN17JASGenericMemPoolC2Ev");
extern "C" void pool_ctor(void *) {}
extern "C" void pool_dtor(void *) asm("_ZN17JASGenericMemPoolD2Ev");
extern "C" void pool_dtor(void *) {}

// ---- running the original ----
// Stubs are entered from the original with its small-data bases: switch to ours and back.
#define XSTR_(x) #x
#define XSTR(x) XSTR_(x)
extern "C" { u32 ourR2, ourR13; }
#define THUNK(name, target)                                                      \
	extern "C" void name(void);                                              \
	asm(".text\n" #name ":\n stwu 1,-32(1); mflr 0; stw 0,36(1); stw 2,8(1); stw 13,12(1)\n" \
	    " lis 12,ourR2@ha; lwz 2,ourR2@l(12); lis 12,ourR13@ha; lwz 13,ourR13@l(12)\n bl " target \
	    "\n lwz 2,8(1); lwz 13,12(1); lwz 0,36(1); mtlr 0; addi 1,1,32; blr\n");
THUNK(t_read, "CARDRead")
THUNK(t_write, "CARDWrite")
THUNK(t_get, "CARDGetStatus")
THUNK(t_set, "CARDSetStatus")
THUNK(t_serial, "CARDGetSerialNo")
THUNK(t_time, "OSGetTime")
THUNK(t_cal, "OSTicksToCalendarTime")
THUNK(t_newfile, "_ZN17SaveData_804AFB3011fn_803B933CEP17SaveFile_803B950Cl")
THUNK(t_res, "_Z26getMain2DResource_804030C4mPKc")

extern "C" { u32 target; }
extern "C" void tramp(void);
asm(".text\n.globl tramp\ntramp:\n stwu 1,-32(1); mflr 0; stw 0,36(1); stw 2,8(1); stw 13,12(1)\n"
    " lis 12,target@ha; lwz 12,target@l(12); mtctr 12\n"
    " lis 2,(" XSTR(ORIG_R2) ")@h; ori 2,2,(" XSTR(ORIG_R2) ")@l\n"
    " lis 13,(" XSTR(ORIG_R13) ")@h; ori 13,13,(" XSTR(ORIG_R13) ")@l\n bctrl\n"
    " lwz 2,8(1); lwz 13,12(1); lwz 0,36(1); mtlr 0; addi 1,1,32; blr\n");
typedef long (*SaveFn)(CARDFileInfo *, void *, void *, ul, ul);
#define ORIG_SAVE(a) (target = (a), (SaveFn)(void *)tramp)

static void patch(u32 at, void (*to)(void)) {
	u32 a = (u32)to, *p = (u32 *)at;
	p[0] = 0x3D800000 | a >> 16;       // lis r12
	p[1] = 0x618C0000 | (a & 0xFFFF);  // ori r12
	p[2] = 0x7D8903A6;                 // mtctr r12
	p[3] = 0x4E800420;                 // bctr
	DCFlushRange(p, 16);
	ICInvalidateRange(p, 16);
}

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
	patch(0x80057EBC, t_read);
	patch(0x80058238, t_write);
	patch(0x80058478, t_get);
	patch(0x80058700, t_set);
	patch(0x80058748, t_serial);
	patch(0x800463E0, t_time);
	patch(0x80046600, t_cal);
	patch(0x803B933C, t_newfile);
	patch(0x804030C4, t_res);
}

// ---- random saves ----
// Every limited field of a save file at one below, at, or one above the limit the loader checks
// (offset, width, count, limit), so that an off-by-one shows.
static void edge_file(u8 *f) {
	static const u32 lim[][4] = { { 0x0C, 4, 2, 99999 }, { 0x14, 2, 2, 999 }, { 0x18, 2, 32, 99 }, { 0x58, 1, 1, 99 },
		{ 0x59, 1, 1, 119 }, { 0x5B, 1, 1, 1 }, { 0x5C, 1, 2, 1 }, { 0x5E, 1, 2, 1 }, { 0x66, 1, 1, 99 }, { 0x67, 1, 1, 1 },
		{ 0x68, 1, 2, 1 } };
	fill(f, 0xC8); // flag words stay random
	for (u32 i = 0; i < sizeof lim / sizeof lim[0]; i++)
		for (u32 k = 0; k < lim[i][1 + 1]; k++) {
			u32 v = lim[i][3] - 1 + rnd() % 3;
			u8 *p = f + lim[i][0] + k * lim[i][1];
			if (lim[i][1] == 4) *(u32 *)p = v;
			else if (lim[i][1] == 2) *(u16 *)p = v;
			else *p = v;
		}
}

static void random_file(u8 *f) {
	u32 kind = rnd() % 5;
	if (kind == 0) memset(f, 0, 0xC8); // never written
	else if (kind == 1) fill(f, 0xC8);
	else if (kind == 4) edge_file(f);
	else
		for (int i = 0; i < 0xC8; i++) f[i] = (rnd() & 3) ? rnd() % 3 : rnd(); // mostly small values
	if (kind && (rnd() & 3)) { // usually give it the right checksum
		target = 0x803BACF8;
		((void (*)(void *, u8))(void *)tramp)(f, 0);
	}
}

static void put_stub_resource(u8 *r) { // a ResTIMG header: data offset at 0x1C, palette count at 0xA
	fill(r, 0x1000);
	*(u16 *)(r + 0xA) = rnd() % 256;
	*(u32 *)(r + 0x1C) = 0x20;
}

struct Out { long ret; u32 ntrace, trace[64]; u8 card[0x6000], stat[0x6C], files[FILES], bodies[BODIES]; };
static Out a, b;
static u8 card0[0x6000], stat0[0x6C], src[FILES], dst[FILES], bodyDst[BODIES], bodies1[BODIES], bodies2[BODIES], validStat[0x6C];

// The sound mode and option bytes the writer copies into each image.
static void set_options(void) { fill((u8 *)0x80529DEC + 0x244, 3); }

static void run(Out *o, int writer, int ours) {
	memcpy(card, card0, sizeof card);
	memcpy(stat, stat0, sizeof stat);
	ntrace = calls = 0;
	memset(dst, 0xEE, sizeof dst);
	memset(bodyDst, 0xEE, sizeof bodyDst);
	CARDFileInfo file = { 0, 0, 0, 0x6000, 5 };
	// the unit's own buffers, one set per version, starting equal
	u8 *img1 = ours ? lbl_8051E2C0 : (u8 *)0x8051E2C0, *img2 = ours ? lbl_805202C0 : (u8 *)0x805202C0;
	u8 *first = ours ? lbl_805222C0 : (u8 *)0x805222C0;
	u8 *b1 = ours ? lbl_805242C0 : (u8 *)0x805242C0, *b2 = ours ? lbl_80526020 : (u8 *)0x80526020;
	memset(img1, 0x5A, SECTOR);
	memset(img2, 0x5A, SECTOR);
	memset(first, 0x5A, SECTOR);
	memcpy(b1, bodies1, BODIES);
	memcpy(b2, bodies2, BODIES);
	SaveFn fn = writer ? (ours ? fn_803BBF08 : ORIG_SAVE(0x803BBF08)) : (ours ? fn_803BAEF4 : ORIG_SAVE(0x803BAEF4));
	o->ret = fn(&file, writer ? src : dst, writer ? 0 : bodyDst, FILES, BODIES);
	o->ntrace = ntrace;
	memcpy(o->trace, trace, sizeof trace);
	memcpy(o->card, card, sizeof card);
	memcpy(o->stat, stat, sizeof stat);
	memcpy(o->files, dst, FILES);
	memcpy(o->bodies, bodyDst, BODIES);
}

static int differ(const char *who, int i) {
	static int shown;
	int bad = a.ret != b.ret || a.ntrace != b.ntrace || memcmp(a.trace, b.trace, a.ntrace * 4) ||
	          memcmp(a.card, b.card, sizeof a.card) || memcmp(a.stat, b.stat, sizeof a.stat) ||
	          memcmp(a.files, b.files, FILES) || memcmp(a.bodies, b.bodies, BODIES);
	if (bad && shown++ < 6) {
		printf("%s case %d: ret %ld/%ld calls %u/%u card %d stat %d data %d %d\n", who, i, a.ret, b.ret, (unsigned)a.ntrace,
		       (unsigned)b.ntrace, !!memcmp(a.card, b.card, sizeof a.card), !!memcmp(a.stat, b.stat, sizeof a.stat),
		       !!memcmp(a.files, b.files, FILES), !!memcmp(a.bodies, b.bodies, BODIES));
		for (u32 k = 0; k < a.ntrace && k < b.ntrace; k++)
			if (a.trace[k] != b.trace[k]) { printf("  first differing call word %u: %08x/%08x\n", (unsigned)k, (unsigned)a.trace[k], (unsigned)b.trace[k]); break; }
		for (u32 k = 0; k < FILES; k++)
			if (a.files[k] != b.files[k]) { printf("  data byte %03x (file %u): %02x/%02x\n", (unsigned)k, (unsigned)k / 0xC8, a.files[k], b.files[k]); break; }
	}
	return bad;
}

#define N 3000
int main(void) {
	SYS_STDIO_Report(true);
	asm volatile("mr %0,2; mr %1,13" : "=r"(ourR2), "=r"(ourR13));
	load_original();

	// a status block the loader accepts is the one the original writer sets
	put_stub_resource(banner);
	put_stub_resource(icon);
	memset(stat0, 0, sizeof stat0);
	run(&a, 1, 0);
	memcpy(validStat, a.stat, sizeof validStat);

	u32 badW = 0, badR = 0, accepted = 0;
	for (int i = 0; i < N; i++) { // the writer
		put_stub_resource(banner);
		put_stub_resource(icon);
		fill(card0, sizeof card0);
		if (rnd() & 1) memcpy(stat0, validStat, sizeof stat0);
		else fill(stat0, sizeof stat0);
		fill(src, sizeof src);
		fill(bodies1, BODIES);
		fill(bodies2, BODIES);
		set_options();
		failAt = (rnd() % 4) ? 0 : 1 + rnd() % 6; // some card calls fail
		run(&a, 1, 0);
		run(&b, 1, 1);
		badW += differ("write", i);
	}
	for (int i = 0; i < N; i++) { // the loader
		fill(card0, sizeof card0);
		for (int image = 0; image < 2; image++)
			for (int f = 0; f < 3; f++) random_file(card0 + SECTOR * (image + 1) + 0xA + f * 0xC8);
		if (rnd() % 5) memcpy(stat0, validStat, sizeof stat0);
		else fill(stat0, sizeof stat0);
		failAt = (rnd() % 6) ? 0 : 1 + rnd() % 5;
		run(&a, 0, 0);
		run(&b, 0, 1);
		accepted += a.ret == 0;
		badR += differ("load", i);
	}
	printf("RESULT writer %u of %d differ, loader %u of %d differ (%u loads succeeded)\n", (unsigned)badW, N, (unsigned)badR, N,
	       (unsigned)accepted);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
