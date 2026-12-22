/* The Dolphin CARD API over files, for the Wii port (docs/WII_SAVE_COMPAT.md).
   One virtual card on channel 0 in a directory on SD or USB. Each file is a standard
   `.gci` (0x40-byte directory entry as on the card, then the data blocks), named
   `<company>-<gamecode>-<name>.gci` like Dolphin's GCI folder, so a file can be moved to or
   from a real card or an emulator. The CARD_* functions keep the Dolphin names and
   semantics the game uses (all synchronous); writes are durable (fsync) inside a save window. */
#pragma once

/* OS_TIMER_CLOCK (the GameCube's, see os_shim.h); the card stamps files in seconds since 2000 from
   OSGetTime(). sdk_shim.c asserts it against the real constant. */
#define CARD_TIMER_HZ 40500000u

/* Where the virtual card lives (created if missing). Default: "sd:/fsa/saves". */
void OSCardSetDirectory(const char *dir);
