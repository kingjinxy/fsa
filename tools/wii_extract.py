#!/usr/bin/env python3
"""Write config.yml's extract: blobs from orig/sys/main.dol, as `dtk dol split` would (no dtk needed)."""
import re, struct, pathlib
root = pathlib.Path(__file__).resolve().parent.parent
cfg = root / "config/G4SE01"
dol = (root / "orig/sys/main.dol").read_bytes()
# DOL header: 18 file offsets, 18 load addresses, 18 sizes.
h = struct.unpack(">54I", dol[:0xD8])
secs = list(zip(h[:18], h[18:36], h[36:]))
syms = {m[1]: (int(m[2], 16), int(m[3], 16)) for m in re.finditer(
    r"^(\S+) = \S+:0x([0-9A-F]+); //.*?size:0x([0-9A-F]+)", (cfg / "symbols.txt").read_text(), re.M)}
for name, header in re.findall(r"- symbol: (\S+)\n\s+header: (\S+)", (cfg / "config.yml").read_text()):
    addr, size = syms[name]
    off = next(o + addr - a for o, a, n in secs if a <= addr and addr + size <= a + n)
    out = root / "build/G4SE01/include" / header
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("".join(f"0x{b:02X},\n" for b in dol[off:off + size]))
    print(out.relative_to(root), hex(size))
