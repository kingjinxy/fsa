// 16:9 (tools/wii_patch.py puts this at the end of tu_8013AAD4.cpp). The game lays its 2D out on a 4:3 picture 608 wide,
// which the TV stretches. During play, everything 2D is drawn at 3/4 of its width around an anchor: the corner panels
// around their side of the screen, boxes around the middle, what follows a player around that player. What fills the
// screen (fades, backgrounds) and the menus outside play are left as they are.
#include "JSystem/J2D/J2DPane.h"
#include <string.h>

extern "C" int port_wide;
#define PORT_CORNERS -1000.0f
#define PORT_OFF -2000.0f
f32 port_anchor = 304.0f; // for the next layout only: an x, or PORT_CORNERS
bool port_squeezed;       // until the next setPort_8013B490
static f32 squeezedAt;

// The anchor of a corner panel, or of the ones between them in Shadow Battle.
static f32 corner(f32 x) { return x < 203.0f ? 0.0f : x > 405.0f ? 608.0f : 304.0f; }

bool port_squeezes() {
    return port_wide && isGameModeSet() && gGameRoot_8053AAF8->field_0x4c != GAME_MODE_C;
}

static void squeeze(const J2DGrafContext* graf, f32 anchor) {
    port_squeezed = anchor != PORT_OFF && port_squeezes();
    squeezedAt = anchor;
    Mtx44 m;
    memcpy(m, graf->mMtx44, sizeof m);
    if (port_squeezed) {
        m[0][3] += 0.25f * anchor * m[0][0];
        m[0][0] *= 0.75f;
    }
    GXSetProjection(m, GX_ORTHOGRAPHIC);
}

void port_squeeze(f32 anchor) {
    if (port_wide) squeeze(gGameRoot2_8053AB10->field_0x10, anchor);
}

// The same for a clipping box, in pixels.
void port_squeeze_box(const J2DOrthoGraph* graf, JGeometry::TBox2f* box) {
    if (port_squeezed) {
        f32 at = 0.25f * squeezedAt * graf->getWidthPower();
        box->i.x = at + 0.75f * box->i.x;
        box->f.x = at + 0.75f * box->f.x;
    }
}

// Before each group of a layout (screen, ROOT, group) is drawn, and with NULL after the last.
void port_group(J2DPane* root, const J2DPane* group, const J2DGrafContext* graf) {
    J2DPane* screen = port_wide ? root->getParentPane() : NULL;
    if (!screen || screen->getParentPane() || graf->getGrafType() != J2DGraf_Ortho) {
        return;
    }
    f32 anchor = port_anchor;
    if (!group) {
        anchor = PORT_OFF;
        port_anchor = 304.0f;
    } else if (group->mBounds.f.x - group->mBounds.i.x >= 600.0f) {
        anchor = PORT_OFF;
    } else if (anchor == PORT_CORNERS) {
        anchor = corner(root->mGlobalBounds.i.x - root->mBounds.i.x + group->mOffset.x +
                        0.5f * (group->mBounds.i.x + group->mBounds.f.x));
    }
    squeeze(graf, anchor);
}

// Where x on the screen is in the layout of the corner panel at panelX.
f32 port_layout_x(f32 panelX, f32 x) {
    return port_squeezes() ? corner(panelX) + (x - corner(panelX)) * (4.0f / 3.0f) : x;
}
