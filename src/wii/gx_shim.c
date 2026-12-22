#include <ogc/gx.h>
#include <wii/gx_shim.h>

void GXPeekARGB(u16 x, u16 y, u32 *argb) {
    GXColor c;
    GX_PeekARGB(x, y, &c);
    *argb = (u32)c.a << 24 | (u32)c.r << 16 | (u32)c.g << 8 | c.b;
}
