/* GX calls whose libogc version is not a rename. */
#pragma once
#include <gctypes.h>
/* Dolphin stores the pixel as the big-endian word 0xAARRGGBB, so the bytes of
   *argb are A, R, G, B. libogc's GX_PeekARGB fills a GXColor (r, g, b, a). */
void GXPeekARGB(u16 x, u16 y, u32 *argb);
