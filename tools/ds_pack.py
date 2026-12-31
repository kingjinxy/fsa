#!/usr/bin/env python3
"""Make the two files the port sends a DS through the Download Station client (src/wii/ds_host.c),
LZO-compressed as FIX94/wii-ds-rom-sender sends them: put outdir's files in sd:/fsa/ds/.
Needs the system's liblzo2.
usage: ds_pack.py client.nds demomenu.bin outdir"""
import ctypes as C, pathlib, struct, subprocess, sys, tempfile

root = pathlib.Path(__file__).resolve().parent.parent
lzo = C.CDLL("liblzo2.so.2")
size = C.c_ulong


def pack(data):
    out, n = C.create_string_buffer(2 * len(data) + 64), size()
    work = C.create_string_buffer(14 * 16384 * 2)  # LZO1X_999_MEM_COMPRESS
    assert lzo.lzo1x_999_compress(data, size(len(data)), out, C.byref(n), work) == 0
    if n.value + 16 >= len(data):
        return data
    packed = C.create_string_buffer(out.raw[:n.value], n.value)
    back, m = C.create_string_buffer(data, len(data)), size(len(data))
    assert lzo.lzo1x_optimize(packed, n, back, C.byref(m), None) == 0  # quicker to unpack on the DS
    assert lzo.lzo1x_decompress_safe(packed, n, back, C.byref(m), None) == 0 and back.raw[: m.value] == data
    whole = b"LZOn\x00\x2f\xf1\x71" + struct.pack(">II", len(data), n.value) + packed.raw
    return whole + bytes(len(whole) & 1)


nds, menu, out = map(pathlib.Path, sys.argv[1:])
with tempfile.TemporaryDirectory() as d:
    so = pathlib.Path(d, "ds_image.so")
    subprocess.run(["cc", "-shared", "-fPIC", "-O2", root / "src/wii/ds_image.c", "-o", so], check=True)
    buf, nds_data = C.create_string_buffer(1 << 19), nds.read_bytes()
    n = C.CDLL(str(so)).ds_haxx(nds_data, len(nds_data), buf, len(buf))
    assert n, "not a program ds_haxx can wrap"
out.mkdir(parents=True, exist_ok=True)
for name, data in ("program.bin", buf.raw[:n]), ("menu.bin", menu.read_bytes()):
    packed = pack(data)
    (out / name).write_bytes(packed)
    print(f"{name}: {len(data)} -> {len(packed)} bytes")
