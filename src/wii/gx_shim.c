#include <ogc/gx.h>
#include <wii/gx_shim.h>

void GXPeekARGB(u16 x, u16 y, u32 *argb) {
    GXColor c;
    GX_PeekARGB(x, y, &c);
    *argb = (u32)c.a << 24 | (u32)c.r << 16 | (u32)c.g << 8 | c.b;
}

/* libogc has no scissor getter: remember it. GXInit's default is the whole 640x480 EFB. */
static u32 scissor[4] = {0, 0, 640, 480};

void GXSetScissor(u32 x, u32 y, u32 w, u32 h) {
    scissor[0] = x, scissor[1] = y, scissor[2] = w, scissor[3] = h;
    GX_SetScissor(x, y, w, h);
}

void GXGetScissor(u32 *x, u32 *y, u32 *w, u32 *h) {
    *x = scissor[0], *y = scissor[1], *w = scissor[2], *h = scissor[3];
}
