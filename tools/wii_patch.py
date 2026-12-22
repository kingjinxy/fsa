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
for path in [*ENDS, screen, "src/game/act_hyrule_castle_barrier.cpp"]:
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
    if not game:
        target.parent.mkdir(parents=True, exist_ok=True)
        text = f'#line 1 "{path}"\n' + text
    target.write_text(text, encoding="latin-1")
