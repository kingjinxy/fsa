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

/* The SDK's GXSetZScaleOffset rewrites the depth range of the current viewport, which libogc can't:
   remember near and far. (The SDK also keeps the scale for later viewports; the game only sets
   1.0 and 0.0, which changes the range by 1 part in 16 million, so it is not kept.) */
static f32 vpNear = 0.0f, vpFar = 1.0f;

void GXSetViewport(f32 x, f32 y, f32 w, f32 h, f32 nearz, f32 farz) {
    vpNear = nearz, vpFar = farz;
    GX_SetViewport(x, y, w, h, nearz, farz);
}

static void xfRegister(u32 reg, f32 value) {
    wgPipe->U8 = 0x10;
    wgPipe->U32 = 0x1000 + reg;
    wgPipe->F32 = value;
}

void GXSetZScaleOffset(f32 scale, f32 offset) {
    f32 oz = offset * 1.6777215e7f;
    f32 sz = scale * 1.6777215e7f + 1.0f;
    f32 zmin = vpNear * sz, zmax = vpFar * sz;
    xfRegister(0x1C, zmax - zmin);
    xfRegister(0x1F, oz + zmax);
}
