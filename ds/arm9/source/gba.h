// The GBA program the Wii sends, running on the DS (gba.c).
#include "shared.h"

#define GBA_X 8 // where the 240x160 picture is on the DS's 256x192
#define GBA_Y 16

typedef struct { uint32_t boots, records, drops, unknown; } GbaState; // for the text screen
extern volatile GbaState gbaState;

void gbaStart(volatile Shared* sh); // sh through the uncached image of main RAM
void gbaVBlank(void);               // at every vertical blank, from the main thread
