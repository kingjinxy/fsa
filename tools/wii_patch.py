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
MODE = "src/game/game_root_80134C04.cpp"  # lockstep runs (diag.c) start each stage from one seed
for path in [*ENDS, screen, "src/game/act_hyrule_castle_barrier.cpp", BOOT, ROOT, GBA, HIT, KNOCK, MODE]:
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
    if not game:
        target.parent.mkdir(parents=True, exist_ok=True)
        text = f'#line 1 "{path}"\n' + text
    target.write_text(text, encoding="latin-1")
