/* OS_RESET_RESTART for the Wii port: reload this program's DOL and jump to its
   entry, as the GameCube IPL does after a reset (docs/WII_OS_SHIM.md). */
#pragma once
#include <gctypes.h>

/* Call first in main(). Reads the DOL (path, or argv[0] if NULL; needs the file system up) into MEM2, or finds the one an earlier run
   left there, sets OSBootResetCode from the previous run's reset code and installs
   OSRestartHook. Does nothing (RESTART then leaves to the menu) if the DOL can't be read. */
void OSRelaunchInit(const char *path);

/* The same from a DOL already in memory (tests; a loader that has the image). */
void OSRelaunchFromMemory(const void *dol, u32 n);
