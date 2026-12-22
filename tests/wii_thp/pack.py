#!/usr/bin/env python3
"""Split THP movies into chunk files for the test: u32 count, then per frame u32 stride, 8 pad, JPEG data.
Also prints the original DOL's r2/r13 bases.  usage: pack.py outdir main.dol movie.thp..."""
import struct, sys, pathlib
out, dol, movies = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]).read_bytes(), sys.argv[3:]
LIMIT = 6 << 20  # main.dol and a chunk both sit in MEM1 with the test
chunks, frames = [], []
def flush():
    global frames
    if frames:
        chunks.append(struct.pack(">I12x", len(frames)) + b"".join(frames)); frames = []
for path in movies:
    d = pathlib.Path(path).read_bytes()
    n, size, comp, off = struct.unpack(">I I", d[20:28])[0], 0, 0, 0
    n, size = struct.unpack(">II", d[20:28])
    comp, off = struct.unpack(">I", d[32:36])[0], struct.unpack(">I", d[40:44])[0]
    ncomp = struct.unpack(">I", d[comp:comp + 4])[0]
    for _ in range(n):
        nxt, _prev, isize = struct.unpack(">III", d[off:off + 12])
        start = off + 8 + 4 * ncomp
        jpeg = d[start:start + isize]
        stride = (16 + len(jpeg) + 32 + 31) & ~31
        frames.append((struct.pack(">I12x", stride) + jpeg).ljust(stride, b"\0"))
        off, size = off + size, nxt
        if sum(map(len, frames)) > LIMIT: flush()
flush()
for i, c in enumerate(chunks): (out / f"part{i:02}.bin").write_bytes(c)
# __init_registers: lis rN,hi; ori rN,rN,lo
words = struct.unpack(f">{len(dol) // 4}I", dol[:len(dol) & ~3])
base = {}
for a, b in zip(words, words[1:]):
    for r, lis, ori in ((2, 0x3C40, 0x6042), (13, 0x3DA0, 0x61AD)):
        if a >> 16 == lis and b >> 16 == ori: base.setdefault(r, (a & 0xFFFF) << 16 | b & 0xFFFF)
print(f"-DORIG_R2=0x{base[2]:08X} -DORIG_R13=0x{base[13]:08X}")
