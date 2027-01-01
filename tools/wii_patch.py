#!/usr/bin/env python3
"""Fixes for code that MWCC tolerates and GCC -O2 does not, applied to copies for the Wii build only
(the matching sources must stay as they are). Line numbers are kept. usage: wii_patch.py outdir
Game files are patched in outdir/gamesrc (wii_multichar.py's copies); others go to outdir/patched/<path>."""
import pathlib, re, sys

J = "libs/jsystem/JSystem/"
# Functions that run off their end: GCC lets them run into the next function. `True` etc. is what
# they return here (no caller reads do_tag_'s result); the rest are stubs nothing calls, which trap.
ENDS = {
    J + "JMessage/processor.cpp": {
        r"TProcessor::do_tag_": "return true", r"TSequenceProcessor::do_tag_": "return true",
        r"TRenderingProcessor::do_tag_": "return true",
        **{p: None for p in (r"TProcessor::popCurrent\(\)", r"::toString_status", r"::toValue_status",
                             r"::on_jump_register", r"::on_branch_register", r"::on_branch_query",
                             r"::process_setMessageIndex_reserved_", r"::process_setMessageCode_\(")}},
    J + "JAudio/System/JASDSPChannel.cpp": {p: None for p in (
        r"::getNumUse", r"::getNumFree", r"::getNumBreak", r"::getBlockCounter", r"::getRemainSamples")},
    J + "JAudio/System/JASDSPInterface.cpp": {p: None for p in (
        r"getDSPHandleNc", r"getFXHandle\(", r"getFXHandleNc", r"TChannel::getBlockCounter",
        r"TChannel::getRemainSamples")},
    J + "JAudio/System/JASHeapCtrl.cpp": {r"JASSolidHeap::getRemain": None},
    J + "JAudio/Utility/JAUStreamFileTable.cpp": {r"::getFilePath_fromEntry": None},
    J + "J2DGraph/J2DBloSaver.cpp": {r"CTextureNameConnect::get\(": None},
    J + "JParticle/JPAEmitter.cpp": {r"::getDrawCount": None},
    J + "JParticle/JPAParticle.cpp": {r"::getWidth\(const": None, r"::getHeight\(const": None},
    J + "JParticle/JPAResourceManager.cpp": {r"::checkUserIndexDuplication": None},
    "src/game/act_big_moldorm_80147B50.cpp": {r"u16 dirToAngle": None},
}


def add_end(text, signature, statement):
    m = re.search(r"^[A-Za-z][^\n;]*" + signature + r"[^\n;]*?(\{|\n\{)", text, re.M)
    assert m, signature
    depth, i = 0, m.end() - 1
    while True:
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        if depth == 0:
            return text[:i] + f" {statement or '__builtin_trap()'}; " + text[i:]
        i += 1


def sub(text, pattern, replacement, count):
    text, n = re.subn(pattern, replacement, text)
    assert n == count, (pattern, n)
    return text


out = pathlib.Path(sys.argv[1])
screen = J + "J2DGraph/J2DScreen.cpp"
# Progressive scan follows the Wii's setting: no prompt, and the mode is picked at boot.
BOOT = "src/game/boot_loader_803FF2C4.cpp"
ROOT = "src/game/tu_801344C0.cpp"
GBA = "src/game/tu_80301CD0.cpp"  # logging: sprites wanted per frame against what a record holds. With gba_smooth
# (sd:/fsa/smooth), the on-screen GBA view (players without a GBA) is redrawn whole every frame.
# fn_802710C8 reads `requested` unset for hit kinds 0xd-0xf. In main.dol that register (r29) still
# holds the caller's `hit`: whether the attacked player has been hit earlier in its loop.
HIT, KNOCK = "src/game/tu_8022AD64.cpp", "src/game/player_8026FC20.cpp"
KEYS = "src/game/tu_803006E8.cpp"  # a GBA's buttons keep the screen from dimming (src/wii/dim.c)
LOST = "src/game/gba_connect_error_window_80441A1C.cpp"  # a lost GBA or DS is waited for, not sent to the title
POLL = "src/game/tu_803099FC.cpp"
MODE = "src/game/game_root_80134C04.cpp"  # lockstep runs (diag.c) start each stage from one seed
# 16:9, chosen in the start menu (src/wii/menu.c). Only what is drawn changes: the game's own matrices, and so its checks
# of what is on the screen, stay 4:3.
CAMERA, EFFECTS, MOVIE = "src/game/camera_8030C058.cpp", "src/game/effect_system_8013C5C8.cpp", "src/game/thp_read_thread_80427D2C.cpp"
# The 2D of play is not stretched either: src/wii/hud.inc.
G = "src/game/"
PANE, PORT, HUD = J + "J2DGraph/J2DPane.cpp", G + "tu_8013AAD4.cpp", G + "hud_mgr_8043A0E8.cpp"
ADVENTURE, BATTLE, DIGITS = G + "adventure_hud_80418B64.cpp", G + "battle_hud_8042165C.cpp", G + "rupee_digit_sprites_8045560C.cpp"
CORNERS = [G + f + ".cpp" for f in (
    "button_icons_80440BF4", "mg_fishing_screen_8044998C", "mg_horse_race_screen_804455E0", "mg_kokko_screen_80447618",
    "mg_oni_screen_804465B8", "mg_shooting_screen_80447FAC", "mg_volleyball_screen_8044A828", "tu_80448940")]
MESSAGE, VIEW, FRAME = G + "tu_803944C8.cpp", G + "tile_map_802F5040.cpp", G + "gba_window_80432638.cpp"
SQUEEZED = [HUD, ADVENTURE, BATTLE, DIGITS, *CORNERS, MESSAGE, VIEW, FRAME, MODE, EFFECTS]
for path in [CAMERA, EFFECTS, MOVIE, *ENDS, screen, "src/game/act_hyrule_castle_barrier.cpp", BOOT, ROOT, GBA, HIT, KNOCK, KEYS, LOST, POLL, MODE,
             PANE, PORT, HUD, ADVENTURE, BATTLE, DIGITS, *CORNERS, MESSAGE, VIEW, FRAME]:
    game = path.startswith("src/game/")
    target = out / "gamesrc" / pathlib.Path(path).name if game else out / "patched" / path
    text = (target if game else pathlib.Path(path)).read_text(encoding="latin-1")
    for signature, statement in ENDS.get(path, {}).items():
        text = add_end(text, signature, statement)
    if path == screen:
        text = sub(text, r"\{ private_set\(stream, flags, nullptr\); \}",
                   "{ return private_set(stream, flags, nullptr); }", 1)
    if path.endswith("act_hyrule_castle_barrier.cpp"):
        # Positions returned as the address of a temporary: GCC returns null. Give each a home.
        text = sub(text, r"return &(JGeometry::TVec3f\([^;]*\));", r"static JGeometry::TVec3f t; t = \1; return &t;", 1)
        text = sub(text, r"p = &(JGeometry::TVec3f\([^;]*\));", r"{ static JGeometry::TVec3f t; t = \1; p = &t; }", 4)
    if path == BOOT:
        text = sub(text, r"if \(VIGetDTVStatus\(\) != 0\) \{", "if (0) {", 1)
        text = sub(text, r"(field_0x10 = 1;\s*)OSSetProgressiveMode\(0\);(\s*\}\s*\} else \{\s*field_0x6c = 4;)", r"\1\2", 1)
        # a cold start picks interlaced and left the switch to the prompt
        text = sub(text, r"(\} else \{\s*JUTVideo::sManager->setRenderMode\()&lbl_8048C17C\);",
                   r"\1OSGetProgressiveMode() ? &lbl_8048C1B8 : &lbl_8048C17C);", 1)
        # hold the logo's fade-in while the TV resyncs to 480p (about 2 s; the TV decides how long it takes)
        text = sub(text, r"(case 0:\n)(\s*field_0x64 \+= 8\.5f;)",
                   r"\1{ static int wait; if (OSGetProgressiveMode() && wait < 120) { wait++; break; } } \2", 1)
    if path == HIT:
        text = sub(text, r"u8 hitPlayerGroup_80238548\(", 'extern "C" { int port_hit; } u8 hitPlayerGroup_80238548(', 1)
        text = sub(text, r"(if \(gPlayerManager_8053AC90->mPlayers\[i\]->fn_802710C8\()", r"port_hit = hit; \1", 1)
    if path == KNOCK:
        text = sub(text, r"bool Player_804A6F38::fn_802710C8\(", 'extern "C" int port_hit; bool Player_804A6F38::fn_802710C8(', 1)
        text = sub(text, r"bool requested;", "bool requested = port_hit;", 1)
    if path == MODE:
        text = sub(text, r"void GameRoot_8049EF20::createModeScreen_80135020\(s32 (\w+)\) \{",
                   r'extern "C" int record; \g<0> if (record && \1 == 7) mRandom.setSeed(12345);', 1)
    if path == ROOT:
        text = sub(text, r"if \(lbl_80529DEC\.mSaveRegion\.f\.field_0x10 == 1\) \{", "if (1) {", 1)
    if path == GBA:
        text = sub(text, r"void cls_804AA8B8::fn_80304FB0\(\) \{",
                   'extern "C" void gba_stats(int, int, int, int); void cls_804AA8B8::fn_80304FB0() {', 1)
        text = sub(text, r"fn_80304D64\(\);(?=\n\})",
                   "for (int p = 0; p < 4; p++) { int n = 0; "
                   "for (int k = 0; k < 16; k++) n += lbl_80504A38[p][k].mActive == 1; "
                   "for (int k = 0; k < 40; k++) n += lbl_80505438[p][k].mActive == 1; "
                   "gba_stats(p, lbl_804DB798[p].field_0xd8 || lbl_804DB798[p].field_0xd9, n, "
                   "lbl_80541618[lbl_8053AD08] - 7); } fn_80304D64();", 1)
    if path == GBA:
        count = ("int n = 0; for (int k = 0; k < 16; k++) n += lbl_80504A38[player][k].mActive == 1; "
                 "for (int k = 0; k < 40; k++) n += lbl_80505438[player][k].mActive == 1; ")
        text = sub(text, r"void fn_803068D0\(cls_804AA858Sub11C\* record\) \{",
                   'extern "C" { extern int gba_smooth; extern unsigned char gba_full[4]; } '
                   'void fn_803068D0(cls_804AA858Sub11C* record) {', 1)
        # hide all of the older table, not only the sprites that are sent every frame
        text = sub(text, r"if \(other\[i\]\.f\.mKind == 2 &&([^{]*?0x45)\) \{",
                   r"if (gba_full[fn_8022F340(record->f.mPlayer)] || (other[i].f.mKind == 2 &&\1)) {", 1)
        text = sub(text, r"(for \(s32 player = 0; player < 4; player\+\+, client\+\+\) \{)", r"\1 gba_full[player] = 0;", 1)
        # on-screen view, everything fits one record: decide before the view takes it
        text = sub(text, r"(fn_80306A94\(player\);\n\s*)(gGameRoot2_8053AB10->field_0x20->fn_802F53F4\(player, record\);)",
                   r"\1{ " + count + r"gba_full[player] = gba_smooth && n <= lbl_80541618[lbl_8053AD08] - 7; } \2", 1)
        # and don't hold a sent sprite back for a frame
        text = sub(text, r"(lbl_80505438\[player\]\[i\]\.mRemove == 1 && )lbl_80505438\[player\]\[i\]\.mTimer == 0\)",
                   r"\1(lbl_80505438[player][i].mTimer == 0 || gba_full[player]))", 1)
        # A GBA switched off and on mid-stage: the game sends its program and base files again, but the stage's only
        # when a stage starts, and fn_8030A258 never calls it back. Send them too: the stage's, the object set a boss
        # may have swapped in, and the maps of the room its player is in.
        text = sub(text, r"(?=void cls_804AA8B8::fn_80304FB0\(\) \{)",
                   "void fn_80303870(s32 player); u8 gba_loading[4]; static char gba_objects[32]; static void gba_resend(s32 player) { "
                   "if (lbl_8053ACD0 && isPlayerBitSet(gGameRoot_8053AAF8, player) && (gGameRoot_8053AAF8->field_0x7f == 0 || "
                   "lbl_80529DEC.mStage_0x118 != 10 || lbl_80529DEC.mLevel_0x11c != 2)) { "
                   "char objects[32]; strcpy(objects, gba_objects); fn_80303870(player); "
                   "if (objects[0] && strcmp(objects, gba_objects)) queueGbaFile_80304C10(player, objects, 0x6017000, 1, 0); "
                   "s32 layer = getPlayerLayer_8023DE58(getRepresentativePlayer_8022EA0C(player)); "
                   "if (layer >= 8 && fn_8022F340(player) == player) { fn_803049F0(player, layer); fn_80304B00(player, layer); } } "
                   "lbl_8053ACE4[player] = gba_loading[player] = 1; } ", 1)
        text = sub(text, r"(?=if \(client->field_0xdc\) \{)", "if (!isQueueBusy(player)) gba_loading[player] = 0; ", 1)
        text = sub(text, r"(client->field_0xdc = 0;)", r"\1 gba_resend(player);", 1)
        text = sub(text, r"(bool queueGbaFile_80304C10\([^{]*\{\s*if \(name == NULL\) \{\s*return false;\s*\})",
                   r"\1 if (address == 0x06017000) strcpy(gba_objects, name);", 1)
        text = sub(text, r"void fn_8030361C\(\) \{", r"\g<0> gba_objects[0] = 0;", 1)  # the stage ends
    if path == POLL:  # and it is back once all of that has arrived
        text = sub(text, r"return lbl_8053ACE4\[slot\];", "extern u8 gba_loading[4]; return lbl_8053ACE4[slot] && !gba_loading[slot];", 1)
    if path == KEYS:
        text = sub(text, r"(client->field_0xd6 = 1;\s*client->field_0xd3 = 0;)",
                   r'{ extern void shim_active() __asm__("shim_active"); if (keys & 0x00FF0300) shim_active(); } \1', 1)
    if path == LOST:
        text = sub(text, r"(case 5:\s*field_0x1c\+\+;)", r"\1 if (mode == 1) field_0x1c = 0;", 1)
    if path == MODE:
        # With sd:/fsa/skip (testing), every stage that starts is the game's first, Lake Hylia.
        skip = (r' if (access("sd:/fsa/skip", 0) == 0) { '
                "lbl_80529DEC.mStage_0x118 = lbl_80529DEC.field_0x128 = 0; "
                "lbl_80529DEC.mLevel_0x11c = lbl_80529DEC.field_0x12c = 0; }")
        for name in ("fn_80135A04", "applyRequestedMode_80135494"):
            text = sub(text, r"void GameRoot_8049EF20::" + name + r"\(s32 mode\) \{",
                       lambda m: 'extern "C" int access(const char*, int); ' + m.group(0) + skip, 1)
    if path == CAMERA:
        # The world camera's projection a third wider, moved to stay inside the level. The menus' views (fn_8030DD8C) load
        # matrices of their own over the camera's: those are left alone. While the screen scrolls to the next area, the
        # limits move from the one area to the other as the camera does (fn_8030E154).
        text = sub(text, r"(?=void Camera_804AA9E4::loadGXState_8030DFE8\(bool copy\) \{)",
                   'extern "C" int port_wide; bool port_widen(const Camera_804AA9E4* c, Mtx44 m) { '
                   "memcpy(m, c->mLoadedProjMtx_0xa4, sizeof(Mtx44)); "
                   "if (!port_wide || m[0][0] == 0.0f || memcmp(m, c->mProjMtx_0x34, sizeof(Mtx44)) || "
                   "memcmp(c->mLoadedViewMtx_0x74, c->mViewMtx_0x4, sizeof(Mtx))) return false; "
                   "f32 narrow = 1.0f / m[0][0], half = narrow * (4.0f / 3.0f), x = -c->mLoadedViewMtx_0x74[0][3]; "
                   "f32 lo = c->mVisibleBox_0x154.i.x, hi = c->mVisibleBox_0x154.f.x; "
                   "if (c->mInTransition_0x1e8) { f32 t = (c->mTransitionTimer_0x1ec + 1) / 30.0f; t = t > 1.0f ? 1.0f : t * t; "
                   "lo = t * lo + (1.0f - t) * c->mNextVisibleBox_0x190.i.x; hi = t * hi + (1.0f - t) * c->mNextVisibleBox_0x190.f.x; } "
                   "if (lo > x - narrow) lo = x - narrow; if (hi < x + narrow) hi = x + narrow; "  # the game looks past the area
                   "f32 to = hi - lo < 2.0f * half ? 0.5f * (lo + hi) : x < lo + half ? lo + half : x > hi - half ? hi - half : x; "
                   "m[0][0] *= 0.75f; m[0][3] = (x - to) * m[0][0]; return true; } ", 1)
        text = sub(text, r"GXSetProjection\(mLoadedProjMtx_0xa4, GX_ORTHOGRAPHIC\);",
                   "Mtx44 wide; port_widen(this, wide); GXSetProjection(wide, GX_ORTHOGRAPHIC);", 1)
        # where the HUD draws what follows something in the world (not isOnScreen_8030C2A8, which passes inRect)
        text = sub(text, r"f32 x = projectRow\(mLoadedProjMtx_0xa4\[0\], v\.x, v\.y, v\.z, 1\.0f\);",
                   "Mtx44 wide; if (!inRect && !normalised) port_widen(this, wide); else memcpy(wide, mLoadedProjMtx_0xa4, sizeof wide); "
                   "f32 x = projectRow(wide[0], v.x, v.y, v.z, 1.0f);", 1)
    if path == EFFECTS:  # effects that show the picture behind them find it with the same view
        text = sub(text, r"(JPADrawInfo info\(gGameRoot2_8053AB10->field_0x24->mDrawInfo_0xe4\);)",
                   r"\1 { Mtx44 wide; if (port_widen(gGameRoot2_8053AB10->field_0x24, wide)) { "
                   r"info.mPrjMtx[0][0] = 0.5f * wide[0][0]; info.mPrjMtx[0][3] = 0.5f + 0.5f * wide[0][3]; } }", 3)
        text = sub(text, r"(?=void EffectSystem_8049F178::fn_8013DB2C\(\) \{)",
                   "bool port_widen(const Camera_804AA9E4* c, Mtx44 m); ", 1)
    if path == MOVIE:  # 4:3 in the middle, black at the sides
        text = sub(text, r"C_MTXOrtho\(m, 0\.0f, h, 0\.0f, w, 0\.0f, -1\.0f\);",
                   "f32 side = port_wide ? w / 6.0f : 0.0f; C_MTXOrtho(m, 0.0f, h, -side, w + side, 0.0f, -1.0f);", 1)
        text = sub(text, r"(?=void THPGXYuv2RgbSetup\(GXRenderModeObj\* rmode\) \{)", 'extern "C" int port_wide; ', 1)
    if path == PANE:
        text = sub(text, r"(scissorBounds\(&scissorBounds, &mClipRect\);)",
                   r"\1 port_squeeze_box((J2DOrthoGraph*)grafContext, &scissorBounds);", 1)
        text = sub(text, r"(iter\.getObject\(\)->draw\(0, 0, grafContext, isOrthoGraf, unkBool\);)(\s*\})",
                   r"port_group(this, iter.getObject(), grafContext); \1\2 "
                   r"port_group(this, nullptr, grafContext);", 1)
        text = sub(text, r"(?=void J2DPane::draw\()", "void port_squeeze_box(const J2DOrthoGraph*, JGeometry::TBox2f*); "
                   "void port_group(J2DPane*, const J2DPane*, const J2DGrafContext*); ", 1)
    if path == PORT:
        text = sub(text, r"(::setPort_8013B490\(\) \{\s*field_0x10->setPort\(\);)",
                   r"\1 extern bool port_squeezed; port_squeezed = false;", 1)
        text += "\n" + pathlib.Path("src/wii/hud.inc").read_text()
    if path in (HUD, ADVENTURE, BATTLE, *CORNERS):  # the panels
        n = {HUD: 0, ADVENTURE: 2, BATTLE: 2}.get(path, 1)
        text = sub(text, r"(?=\b(field_0x4|field_0x18|mScreen)->draw\(0\.0f, 0\.0f, gGameRoot2_8053AB10->field_0x10\);)" if n else r"(?!)",
                   "port_anchor = -1000.0f; ", n)
    if path in (ADVENTURE, BATTLE):  # what is around a player
        text = sub(text, r"(?=field_0x(8|2c)\[i\]->draw\(x, y, field_0x4c\);)", "port_anchor = x + 304.0f; ", 2)
    if path == HUD:
        port = r"(gGameRoot2_8053AB10->setPort_8013B490\(\);)"
        text = sub(text, r"(?=field_0x8->draw\(0\.0f)", "port_anchor = 0.0f; ", 1)  # the place's name, on the left
        text = sub(text, port + r"(?=\s*(field_0xe4--|u8 mode = field_0x256);)", r"\1 port_squeeze(304.0f);", 2)
        text = sub(text, port + r"(?=\s*for \(s32 j = 0; j < 5)",
                   r"\1 port_squeeze(field_0x118[i] + 8.0f * field_0x168[i] * field_0x226[i]);", 1)
        text = sub(text, port + r"(?=\s*switch \(field_0x1d0\[i\]\))",
                   r"\1 port_squeeze(field_0x190[i] + 24.0f * field_0x1b0[i]);", 1)
        text = sub(text, r"(?=field_0x10->draw\(field_0x1c0)",
                   "port_squeeze(field_0x1c8 < 600.0f ? field_0x1c0 + 0.5f * field_0x1c8 : -2000.0f); ", 1)
        # is something under a panel?
        text = sub(text, r"static inline bool outsideBox\([^{]*\{", r"\g<0> px = port_layout_x(x, px);", 1)
        text = sub(text, r"bool HudMgr_804B1920::fn_8043DF24\([^{]*\{", r"\g<0> px = port_layout_x(x, px);", 1)
        text = sub(text, r"f32 margin = (screenUnit\.x - screenOrigin\.x);",
                   r"f32 margin = (\1) * (port_squeezes() ? 4.0f / 3.0f : 1.0f);", 1)
    if path == DIGITS:
        text = sub(text, r"(?=mDigits\[s\.digit\]->draw\()", "port_squeeze(s.x + 0.5f * s.size); ", 1)
    if path == MESSAGE:  # the pictures and the arrow in the text
        text = sub(text, r"screen->draw\(0\.0f, 0\.0f, gGameRoot2_8053AB10->field_0x10\);", r"\g<0> port_squeeze(304.0f);", 1)
        text = sub(text, r"(?=\} else if \(field_0x3b0 != 0\) \{)", "port_squeeze(-2000.0f); ", 1)
    if path == VIEW:  # the pop-up GBA screen around the middle of its frame, the round views in the corners
        text = sub(text, r"(void TileMap_804AA858::drawPlayerPanel_802FB69C\([^{]*\{)",
                   r"\1 IntRect_803004C0 narrow = *rect2; const f32 wide = rect2->field_0x8; if (port_squeezes()) { "
                   r"extern f32 port_window; f32 at = flag ? port_window : player & 1 ? 608.0f : 0.0f; "
                   r"narrow.field_0x0 = 0.25f * at + 0.75f * narrow.field_0x0; narrow.field_0x8 = 0.75f * wide; rect2 = &narrow; }", 1)
        text = sub(text, r"GXSetPointSize\(rect2->field_0x8 \*", "GXSetPointSize(wide *", 1)
    if path == FRAME:
        text = sub(text, r"(void GbaWindow_804B1668::fn_80432750\([^{]*\{)", r"f32 port_window; \1 port_window = x + 0.5f * w;", 1)
        text = sub(text, r"(?=field_0x(4\[[01]\]|c)->draw\(0\.0f)", "port_anchor = port_window; ", 3)
    if path == MODE:
        text = sub(text, r"(?=field_0x(b8|bc|c4)->draw\()", "port_squeeze(304.0f); ", 3)
    if path == EFFECTS:  # the ones of the pause, collection and game over screens
        text = sub(text, r"(?=mEmitterManager->draw\(&info, 8\);)", "port_squeeze(304.0f); ", 1)
    if path in SQUEEZED:
        text = ("extern float port_anchor; void port_squeeze(float); float port_layout_x(float, float); bool port_squeezes();\n"
                "#line 1\n") + text
    if not game:
        target.parent.mkdir(parents=True, exist_ok=True)
        text = f'#line 1 "{path}"\n' + text
    target.write_text(text, encoding="latin-1")
