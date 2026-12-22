#!/usr/bin/env python3
"""Copy sources, rewriting 5-8 character constants ('NIN_Logo') as the 64-bit numbers MWCC makes of them;
GCC silently keeps only the last four characters. usage: wii_multichar.py outdir file..."""
import pathlib, re, sys

TOKEN = re.compile(r"""//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|'((?:\\.|[^'\\\n])+)'""", re.S)


def rewrite(m):
    chars = m.group(1)
    if chars is None:
        return m.group(0)
    if "\\" in chars:
        assert len(re.findall(r"\\x[0-9a-fA-F]{2}|\\[0-7]{1,3}|\\.|.", chars)) <= 4, m.group(0)
        return m.group(0)
    if len(chars) <= 4:
        return m.group(0)
    assert len(chars) <= 8, m.group(0)
    return "0x%Xull" % int.from_bytes(chars.encode("ascii"), "big")


out = pathlib.Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
for f in map(pathlib.Path, sys.argv[2:]):
    text = TOKEN.sub(rewrite, f.read_text(encoding="latin-1"))
    (out / f.name).write_text(f'#line 1 "{f}"\n' + text, encoding="latin-1")
