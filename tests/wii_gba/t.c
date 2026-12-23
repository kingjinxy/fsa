// The SDK's GBA library over the Wii's serial port, against tests/wii_gba/fake_gba.py.
#include <ogc/consol.h>
#include <ogc/pad.h>
#include <ogc/si.h>
#include <ogc/system.h>
#include <stdio.h>
#include <wii/os_shim.h>

// libs/sdk/include/dolphin/gba.h
void GBAInit(void);
s32 GBAReset(s32 chan, u8 *status);
s32 GBAGetStatus(s32 chan, u8 *status);
s32 GBAJoyBootAsync(s32 chan, s32 paletteColor, s32 paletteSpeed, u8 *program, s32 length, u8 *status,
                    void (*callback)(s32 chan, s32 ret));

static volatile s32 booted = -99;
static void done(s32 chan, s32 ret) { (void)chan; booted = ret; }
#ifdef REAL_PROGRAM
// client_thread.bin, generated into the work directory by run.sh (game data, never in git)
static u8 program[] __attribute__((aligned(32))) = {
#include "program.inc"
};
#else
static u8 program[0x1000] __attribute__((aligned(32)));
#endif

static void pause_ms(int ms) {
	OSTime until = OSGetTime() + OSMillisecondsToTicks(ms);
	while (OSGetTime() < until) {}
}

int main(void) {
	SYS_STDIO_Report(true);
	printf("start\n");
	OSTimeInit();
	PAD_Init(); // the game has both on the serial port
	printf("pad ok\n");
	GBAInit();
	printf("gbainit ok\n");
#ifdef REAL_PROGRAM
	// the header patches the game makes before sending: game code, checksum, start tick
	__builtin_memcpy(program + 0xAC, "g4se", 4);
	u8 sum = 0;
	for (int i = 0xA0; i <= 0xBC; i++) sum += program[i];
	program[0xBD] = 0xE7 - sum;
	*(u32 *)(program + 0xC8) = (u32)OSGetTime();
#else
	for (u32 i = 0; i < sizeof program; i++) program[i] = i * 7 + 3;
	__builtin_memcpy(program + 0xAC, "TEST", 4);
#endif

	u8 status = 0;
	s32 r = -1;
	for (int i = 0; i < 200 && r != 0; i++) {
		r = GBAGetStatus(0, &status);
		if (i < 3 || i % 50 == 0) printf("try %d: %d %02x\n", i, (int)r, status);
		pause_ms(20);
	}
	printf("status %d %02x\n", r, status);
	printf("port type %08x\n", (unsigned)SI_GetType(0)); // no GBAReset here: the upload expects a GBA that has not seen one
	r = GBAJoyBootAsync(0, 2, 2, program, sizeof program, &status, done);
	printf("joyboot started %d\n", r);
	for (int i = 0; i < 1000 && booted == -99; i++) pause_ms(10);
	// 0 is success. The fake answers the last check with zeros, so there it ends in UNKNOWN_STATE (3).
	printf("RESULT joyboot ended %d\n", booted);
	pause_ms(100);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
