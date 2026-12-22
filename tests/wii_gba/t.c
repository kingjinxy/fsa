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
static u8 program[0x1000] __attribute__((aligned(32)));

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
	for (u32 i = 0; i < sizeof program; i++) program[i] = i * 7 + 3;
	__builtin_memcpy(program + 0xAC, "TEST", 4);

	u8 status = 0;
	s32 r = -1;
	for (int i = 0; i < 200 && r != 0; i++) {
		r = GBAGetStatus(0, &status);
		if (i < 3 || i % 50 == 0) printf("try %d: %d %02x\n", i, (int)r, status);
		pause_ms(20);
	}
	printf("status %d %02x\n", r, status);
	{ u32 type = SI_GetType(0); s32 reset = GBAReset(0, &status); printf("port type %08x, reset %d %02x\n", (unsigned)type, (int)reset, status); }
	r = GBAJoyBootAsync(0, 2, 2, program, sizeof program, &status, done);
	printf("joyboot started %d\n", r);
	for (int i = 0; i < 1000 && booted == -99; i++) pause_ms(10);
	// the fake answers the last check with zeros, so it ends in GBA_JOYBOOT_UNKNOWN_STATE (3)
	printf("RESULT joyboot ended %d\n", booted);
	pause_ms(100);
	SYS_ResetSystem(SYS_POWEROFF, 0, 0);
	return 0;
}
