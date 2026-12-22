// Boots the game's DSP program (jdsp) with the game's and the SDK's task code, then has it play a
// sine from the ARAM stand-in in MEM2, on Dolphin's low-level DSP emulation.
#include <ogc/cache.h>
#include <ogc/consol.h>
#include <ogc/irq.h>
#include <tuxedo/ppc/clock.h>
#define gettime() PPCGetTickCount()
#define secs_to_ticks(s) ((u64)(s) * PPC_TIMER_CLOCK)
#define millisecs_to_ticks(m) ((u64)(m) * PPC_TIMER_CLOCK / 1000)
#include <ogc/system.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
extern "C" {
#include <wii/ar_shim.h>
void voice_boot(void (*)(void *));
void voice_init(void);
void voice_setup(u8, u32, u32);
void voice_frame(u32, s16 *, s16 *);
void voice_release(u32);
void voice_finish(u16);
u32 DSP_CheckMailFrom(void);
u32 DSPCheckMailFromDSP(void);
u32 DSPReadMailFromDSP(void);
}
int Dsp_Running_Check();
// libogc has these as inlines; the game objects want symbols.
void flushRange(void *p, u32 n) __asm__("DCFlushRange");
void flushRange(void *p, u32 n) { DCFlushRange(p, n); }
void invalRange(void *p, u32 n) __asm__("DCInvalidateRange");
void invalRange(void *p, u32 n) { DCInvalidateRange(p, n); }

static volatile u32 requests;
static void request(void *) { // as JASAudioThread::DSPCallback
	while (!DSPCheckMailFromDSP()) {}
	u32 mail = DSPReadMailFromDSP();
	if (mail >> 16 != 0xF355) printf("bad mail %08x\n", mail);
	else if ((mail & 0xFF00) == 0xFF00) requests = requests + 1;
	else voice_finish(mail);
}

#define SUBFRAMES 7
#define OUT (SUBFRAMES * 80)
static s16 wave[2048] ATTRIBUTE_ALIGN(32), outL[OUT] ATTRIBUTE_ALIGN(32), outR[OUT] ATTRIBUTE_ALIGN(32);

// ADPCM with filter 0 (no prediction): each sample is its 4-bit value times 2^scale.
static u8 adpcm[2048 / 16 * 9] ATTRIBUTE_ALIGN(32);
static void encode(void) {
	for (int b = 0; b < 2048 / 16; b++) {
		u8 *p = adpcm + b * 9;
		p[0] = 10 << 4; // scale 2^10, filter 0
		for (int i = 0; i < 16; i++) {
			int v = (wave[b * 16 + i] + (wave[b * 16 + i] < 0 ? -512 : 512)) / 1024;
			if (v > 7) v = 7;
			if (v < -8) v = -8;
			wave[b * 16 + i] = v * 1024; // what the decoder should produce
			p[1 + i / 2] |= (v & 15) << (i & 1 ? 0 : 4);
		}
	}
}

static bool wait(volatile u32 *v, u32 until) {
	u64 t = gettime() + secs_to_ticks(3);
	while (*v < until && gettime() < t) {}
	return *v >= until;
}

static int ok;
static u32 aram, aramAdpcm;
static u32 render(u8 format) {
	u64 t;
	voice_setup(format, format == 3 ? aram : aramAdpcm, 2048);
	DCFlushRange(outL, sizeof outL);
	DCFlushRange(outR, sizeof outR);
	voice_frame(SUBFRAMES, outL, outR);
	u32 done = 0;
	u32 base = requests;
	for (u32 i = 1; i <= SUBFRAMES; i++) { // release each subframe, as JASDSPChannel::updateAll does
		for (u32 g = 0; g < 4; g++) voice_release(g);
		if (!wait(&requests, base + i)) break;
		done = i;
	}
	t = gettime() + millisecs_to_ticks(100);
	while (gettime() < t) {}
	DCInvalidateRange(outL, sizeof outL);
	DCInvalidateRange(outR, sizeof outR);

	// Best delay and gain of the sine in each output.
	for (int side = 0; side < 2; side++) {
		const s16 *o = side ? outR : outL;
		int peak = 0, lag = 0;
		double best = 1e30, gain = 0;
		for (int i = 0; i < OUT; i++) if (abs(o[i]) > peak) peak = abs(o[i]);
		for (int d = 0; d < 50; d++) {
			double xy = 0, xx = 0, err = 0;
			for (int i = 80; i < OUT - 80; i++) xy += (double)o[i] * wave[i + 50 - d], xx += (double)wave[i + 50 - d] * wave[i + 50 - d];
			double g = xy / xx;
			for (int i = 80; i < OUT - 80; i++) err += (o[i] - g * wave[i + 50 - d]) * (o[i] - g * wave[i + 50 - d]);
			if (err < best) best = err, lag = d, gain = g;
		}
		double rms = sqrt(best / (OUT - 160));
		printf("%c: peak %d, gain %.3f, delay %d mod 50, rms error %.1f\n", side ? 'R' : 'L', peak, gain, lag, rms);
		if (peak > 500 && rms < 0.05 * peak) ok++;
	}
return done;
}

int main() {
	SYS_STDIO_Report(true);
	static u32 stack[4];
	static u8 before[0x10000];
	const u8 *mem2 = (const u8 *)0xD0000000; // start of MEM2, uncached
	ARInit(stack, 4);
	aram = ARAlloc(sizeof wave);
	aramAdpcm = ARAlloc(sizeof adpcm);
	for (int i = 0; i < 2048; i++) wave[i] = (s16)lrintf(8000 * sinf(2 * 3.14159265f * i / 50));
	static ARQRequest r;
	ARQPostRequest(&r, 0, ARQ_TYPE_MRAM_TO_ARAM, ARQ_PRIORITY_HIGH, (u32)wave, aram, sizeof wave, NULL);
	for (u32 i = 0; i < sizeof before; i++) before[i] = mem2[i];

	voice_boot(request);
	u64 t = gettime() + secs_to_ticks(3);
	while (!Dsp_Running_Check() && gettime() < t) {}
	printf("running %d, samples at %08x and %08x\n", Dsp_Running_Check(), (unsigned)aram, (unsigned)aramAdpcm);
	voice_init();

	u32 done = render(3);
	int pcm = ok;
	ok = 0;
	encode(); // wave[] becomes the decoded ADPCM
	ARQPostRequest(&r, 0, ARQ_TYPE_MRAM_TO_ARAM, ARQ_PRIORITY_HIGH, (u32)adpcm, aramAdpcm, sizeof adpcm, NULL);
	u32 done2 = render(0);

	u32 changed = 0, first = 0;
	for (u32 i = 0; i < sizeof before; i++)
		if (mem2[i] != before[i] && !changed++) first = i;
	u32 last = 0;
	for (u32 i = 0; i < sizeof before; i++)
		if (mem2[i] != before[i]) last = i;
	printf("first 64 KiB of MEM2: %u bytes changed (%x to %x); libogc's MEM2 arena starts at %p\n",
	       (unsigned)changed, (unsigned)first, (unsigned)last, SYS_GetArena2Lo());
	printf("RESULT subframes %u+%u, sine outputs PCM %d ADPCM %d\n", (unsigned)done, (unsigned)done2, pcm, ok);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
