#!/usr/bin/env python3
"""A stand-in for a GBA on Dolphin's TCP link: enough of the boot protocol for the SDK's GBAJoyBoot
to upload its program, which is then decrypted and compared with what the host meant to send.
usage: fake_gba.py result.txt"""
import socket, struct, sys, time

# The SDK's constant table (GBAJoyBoot.c D54); the upload's cipher is written in terms of it.
D = [0x18,0xFC,0xC0,0x80,0x7f,0x40,0x3f,0x01,0x00,0x2f,0x2f,0x20] + list(b"Coded by Kawasedo\0\0") + \
    [0x02,0x03,0x04,0x05,0x06,0x07,0x08,0xAC,0xC4,0xF8,0x08,0x10,0xBF,0x18]
k = D[20:]
MUL = (k[3] << k[22]) | (k[1] | (k[4] << k[17]) | (k[4] << k[24]))
ADD = -(k[7] - k[6])
NONCE = bytes([0x52, 0xEB, 0xBD, 0x91])  # the SDK wants bit 15 of the derived key set

def connect(port):
    for _ in range(600):
        try:
            return socket.create_connection(("127.0.0.1", port), timeout=30)
        except OSError:
            time.sleep(0.05)
    sys.exit("no Dolphin")

data, clock = connect(0xd6ba), connect(0xc10c)
clock.setblocking(False)
words, booted, log = [], False, []
reads = 0

def take(n):
    b = b""
    while len(b) < n:
        c = data.recv(n - len(b))
        if not c:
            raise ConnectionError
        b += c
    return b

try:
    while True:
        cmd = take(1)[0]
        try: clock.recv(4096)
        except OSError: pass
        if cmd == 0xFF:
            booted = True
            data.sendall(bytes([0, 4, 0x08]))
        elif cmd == 0x00:
            data.sendall(bytes([0, 4, 0x18 if booted else 0x00]))
        elif cmd == 0x14:
            reads += 1
            data.sendall((NONCE if reads == 1 else b"\0\0\0\0") + bytes([0x18]))
        elif cmd == 0x15:
            w = struct.unpack("<I", take(4))[0]
            words.append(w)
            off = (len(words) - 2) * 4  # words[0] is the key, then the program from offset 0
            data.sendall(bytes([0x20 | ((off & 4) << 2 if off >= 0 else 0)]))
        else:
            log.append("unknown command %02x" % cmd)
except (ConnectionError, OSError):
    pass

# Decrypt: from 0xC0 each word is XORed with a running key, the address and " by ".
program = bytes((i * 7 + 3) & 0xFF for i in range(0x1000))
program = program[:0xAC] + b"TEST" + program[0xB0:]  # as tests/wii_gba/t.c builds it
body, best = words[1:], None
for name, key in (("big", int.from_bytes(NONCE, "big")), ("little", int.from_bytes(NONCE, "little"))):
    key ^= 0x6F646573  # "sedo"
    out = bytearray()
    for i, w in enumerate(body[:len(program) // 4]):
        off = i * 4
        if off > D[43]:
            key = (key * MUL + ADD) & 0xFFFFFFFF
            w ^= key ^ (-(off + (D[11] << 20)) & 0xFFFFFFFF) ^ 0x20796220
        out += struct.pack("<I", w)
    same = sum(a == b for i, (a, b) in enumerate(zip(out, program)) if not 0xC4 <= i < 0xC8)
    if best is None or same > best[0]:
        best = (same, name)
result = "words %d, program bytes matching %d of %d (nonce read %s-endian), reads %d %s" % (
    len(words), best[0] if best else 0, len(program) - 4, best[1] if best else "-", reads, " ".join(log))
open(sys.argv[1], "w").write(result + "\n")
