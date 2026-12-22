/* GXDrawSphere1 from libs/sdk_gx/dolphin/gx/GXDraw.c over libogc's GX (whose vertex descriptor
   lists differ from the SDK's). Built with -ffp-contract=off, as the SDK's file is. */
#include <ogc/gx.h>

/* MSL's sqrtf (std/math.h): frsqrte and three Newton steps in double. */
static f32 msl_sqrtf(f32 x) {
    if (x <= 0.0f) return x;
    double g;
    __asm__("frsqrte %0,%1" : "=f"(g) : "f"((double)x));
    for (int i = 0; i < 3; i++) g = 0.5 * g * (3.0 - g * g * x);
    return (f32)(x * g);
}

static void normalize(f32 v[3]) {
    f32 d = msl_sqrtf((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
    v[0] /= d;
    v[1] /= d;
    v[2] /= d;
}

static void myvertex(f32 v[3], f32 n[3]) {
    GX_Position3f32(v[0], v[1], v[2]);
    GX_Normal3f32(n[0], n[1], n[2]);
}

static void subdivide(u8 depth, f32 v0[3], f32 v1[3], f32 v2[3]) {
    f32 v01[3], v12[3], v20[3];
    if (depth == 0) {
        GX_Begin(GX_TRIANGLES, GX_VTXFMT3, 3);
        myvertex(v0, v0);
        myvertex(v1, v1);
        myvertex(v2, v2);
        GX_End();
        return;
    }
    for (int i = 0; i < 3; i++) {
        v01[i] = v0[i] + v1[i];
        v12[i] = v1[i] + v2[i];
        v20[i] = v2[i] + v0[i];
    }
    normalize(v01);
    normalize(v12);
    normalize(v20);
    subdivide(depth - 1, v0, v01, v20);
    subdivide(depth - 1, v1, v12, v01);
    subdivide(depth - 1, v2, v20, v12);
    subdivide(depth - 1, v01, v12, v20);
}

static f32 idata[12][3] = {
    { -0.5257311f,  0.0f,        0.8506508f },
    {  0.5257311f,  0.0f,        0.8506508f },
    { -0.5257311f,  0.0f,       -0.8506508f },
    {  0.5257311f,  0.0f,       -0.8506508f },
    {  0.0f,        0.8506508f,  0.5257311f },
    {  0.0f,        0.8506508f, -0.5257311f },
    {  0.0f,       -0.8506508f,  0.5257311f },
    {  0.0f,       -0.8506508f, -0.5257311f },
    {  0.8506508f,  0.5257311f,  0.0f },
    { -0.8506508f,  0.5257311f,  0.0f },
    {  0.8506508f, -0.5257311f,  0.0f },
    { -0.8506508f, -0.5257311f,  0.0f },
};

static u8 index[20][3] = {
    {  0,  4,  1 },
    {  0,  9,  4 },
    {  9,  5,  4 },
    {  4,  5,  8 },
    {  4,  8,  1 },
    {  8, 10,  1 },
    {  8,  3, 10 },
    {  5,  3,  8 },
    {  5,  2,  3 },
    {  2,  7,  3 },
    {  7, 10,  3 },
    {  7,  6, 10 },
    {  7, 11,  6 },
    { 11,  0,  6 },
    {  0,  1,  6 },
    {  6,  1, 10 },
    {  9,  0, 11 },
    {  9, 11,  2 },
    {  9,  2,  5 },
    {  7,  2, 11 },
};

/* The SDK also saves and restores vertex format 3; libogc can't read formats back, and only the
   SDK's shape drawing uses that one. */
void GXDrawSphere1(u8 depth) {
    static GXVtxDesc vcd[GX_MAX_VTXDESC_LISTSIZE];
    GX_GetVtxDescv(vcd);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT3, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
    for (int i = 19; i >= 0; i--)
        subdivide(depth, idata[index[i][0]], idata[index[i][1]], idata[index[i][2]]);
    GX_SetVtxDescv(vcd);
}
