/* GX calls whose libogc version is not a rename. */
#pragma once
#include <gctypes.h>
/* Dolphin stores the pixel as the big-endian word 0xAARRGGBB, so the bytes of
   *argb are A, R, G, B. libogc's GX_PeekARGB fills a GXColor (r, g, b, a). */
void GXPeekARGB(u16 x, u16 y, u32 *argb);
void GXSetScissor(u32 x, u32 y, u32 w, u32 h);
void GXGetScissor(u32 *x, u32 *y, u32 *w, u32 *h);
void GXSetViewport(f32 x, f32 y, f32 w, f32 h, f32 nearz, f32 farz);
void GXSetZScaleOffset(f32 scale, f32 offset);
