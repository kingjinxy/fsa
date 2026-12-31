#!/usr/bin/env python3
"""Put the lockstep checker (tools/lockstep_hook.c) into a USA G4SE01 disc image.

    python3 tools/lockstep_disc.py patch game.iso patched.iso   # once
    python3 tools/lockstep_disc.py put patched.iso log.txt      # a port run to check (empty: play normally)

The patched image holds game data: keep it under build/ or outside the repo."""
import os, re, shutil, struct, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get('DEVKITPPC', '/opt/devkitpro/devkitPPC') + '/bin/powerpc-eabi-'
ARENA = 0x80555F80  # __ArenaLo: the hook goes here and the heap starts after it
DATA = 16 << 20
NAME = 'lockstep.bin'
MAGIC = b'FSL1'.ljust(32, b'\0')
PAD, SCENE, STATE, PLAYER = 1, 2, 3, 4


def symbols():
    text = open(ROOT + '/config/G4SE01/symbols.txt').read()
    return {m[1]: int(m[2], 16) for m in re.finditer(r'^(\S+) = [.\w]+:0x([0-9A-F]+);', text, re.M)}


def build_hook(syms):
    """The hook linked at ARENA, bss included, and its symbols."""
    use = ['DVDOpen', 'DVDReadPrio', 'PADRead', 'DCStoreRange', 'gGameRoot_8053AAF8',
           'gPlayerManager_8053AC90', 'lbl_80529DEC']
    mode = syms['createModeScreen_80135020__17GameRoot_8049EF20Fl']
    with tempfile.TemporaryDirectory() as d:
        open(d + '/ld', 'w').write(f'SECTIONS {{ . = {ARENA:#x}; .hook : {{ *(.text*) *(.rodata*) *(.data*) '
                                   f'*(.bss*) *(COMMON) . = ALIGN(32); }} /DISCARD/ : {{ *(.eh_frame) }} }}')
        subprocess.check_call([BIN + 'gcc', '-mcpu=750', '-meabi', '-mhard-float', '-msdata=none', '-O2', '-Wall',
                               '-ffreestanding', '-fno-builtin', '-fno-tree-loop-distribute-patterns', '-nostdlib',
                               '-T', d + '/ld', '-Wl,-e,ls_padread', '-o', d + '/elf', ROOT + '/tools/lockstep_hook.c',
                               *[f'-Wl,--defsym,{s}={syms[s]:#x}' for s in use],
                               f'-Wl,--defsym,createModeScreen_resume={mode + 4:#x}'])
        subprocess.check_call([BIN + 'objcopy', '-O', 'binary', d + '/elf', d + '/bin'])
        names = subprocess.check_output([BIN + 'nm', d + '/elf'], text=True)
        out = {w[2]: int(w[0], 16) for w in (line.split() for line in names.splitlines()) if len(w) == 3}
        return open(d + '/bin', 'rb').read(), out


def patch_dol(dol, syms):
    code, hook = build_hook(syms)
    dol = bytearray(dol)
    off = lambda i, base: struct.unpack_from('>I', dol, base + 4 * i)[0]
    sections = [(off(i, 0x48), off(i, 0x90), off(i, 0)) for i in range(18)]

    def at(addr):
        return next(f + addr - a for a, size, f in sections if size and a <= addr < a + size)

    def word(addr):
        return struct.unpack_from('>I', dol, at(addr))[0]

    def replace(addr, old, new):
        if word(addr) != old:
            raise SystemExit(f'{addr:#x}: expected {old:08x}, found {word(addr):08x} (not USA G4SE01?)')
        struct.pack_into('>I', dol, at(addr), new)

    def branch(src, dst, link=0):
        return 0x48000000 | (dst - src) & 0x03FFFFFC | link

    start, pad_read = syms['read__10JUTGamePadFv'], syms['PADRead']
    call = next(a for a in range(start, start + 0x2C8, 4) if word(a) == branch(a, pad_read, 1))
    replace(call, word(call), branch(call, hook['ls_padread'], 1))
    mode = syms['createModeScreen_80135020__17GameRoot_8049EF20Fl']
    replace(mode, 0x9421FFE0, branch(mode, hook['ls_mode']))
    end = (ARENA + len(code) + 0xFF) & ~0xFF
    hi, lo = (end + 0x8000) >> 16, end & 0xFFFF
    # OSInit's two ways to the arena's start: __ArenaLo, and _stack_addr for retail boots
    for addr, old_hi, old_lo in ((0x8003FBD4, 0x3C608055, 0x38635F80), (0x8003FC0C, 0x3C608055, 0x38633F70)):
        replace(addr, old_hi, 0x3C600000 | hi)
        replace(addr + 4, old_lo, 0x38630000 | lo)
    slot = next(i for i in range(7) if not sections[i][1])
    dol += b'\0' * (-len(dol) % 32)
    for base, value in ((0, len(dol)), (0x48, ARENA), (0x90, len(code))):
        struct.pack_into('>I', dol, base + 4 * slot, value)
    print(f'hook: {len(code)} bytes at {ARENA:#x}, heap starts at {end:#x} ({end - ARENA} bytes less)')
    return bytes(dol + code)


class Disc:
    def __init__(self, f):
        self.f = f
        f.seek(0x420)
        self.dol, self.fst_at, size, _ = struct.unpack('>4I', f.read(16))
        f.seek(self.fst_at)
        self.fst = f.read(size)
        self.count = struct.unpack_from('>I', self.fst, 8)[0]
        self.names = self.fst[12 * self.count:]

    def files(self):
        for i in range(1, self.count):
            word, start, size = struct.unpack_from('>3I', self.fst, 12 * i)
            if not word >> 24:
                name = self.names[word & 0xFFFFFF:].split(b'\0')[0].decode('latin-1')
                yield name, start, size

    def find(self, wanted):
        return next(((start, size) for name, start, size in self.files() if name == wanted), None)


def patch(source, target):
    syms = symbols()
    with open(source, 'rb') as f:
        if f.read(6) != b'G4SE01':
            raise SystemExit(f'{source}: not a plain USA G4SE01 image (.iso/.gcm)')
        disc = Disc(f)
        if disc.find(NAME):
            raise SystemExit(f'{source}: already patched')
        f.seek(disc.dol)
        header = f.read(0x100)
        size = max(sum(struct.unpack_from('>I', header, base + 4 * i)[0] for base in (0, 0x90)) for i in range(18))
        f.seek(disc.dol)
        dol = patch_dol(f.read(size), syms)
        length = f.seek(0, 2)

    # a root entry appended after the last one, its name after the last name
    fst = bytearray(disc.fst[:12 * disc.count])
    struct.pack_into('>I', fst, 8, disc.count + 1)
    names = disc.names + NAME.encode() + b'\0'
    total = 12 * (disc.count + 1) + len(names)

    # everything new goes in one unused stretch of the image
    align = lambda v: (v + 0x7FFF) & ~0x7FFF
    need = align(len(dol)) + align(total) + DATA
    used = sorted([(0, 0x100000), (disc.dol, disc.dol + len(dol)), (disc.fst_at, disc.fst_at + len(disc.fst))] +
                  [(start, start + n) for _, start, n in disc.files()])
    edge = 0
    for start, stop in used + [(length, length)]:
        if start - align(edge) >= need:
            break
        edge = max(edge, stop)
    else:
        raise SystemExit(f'{source}: no unused {need >> 20} MiB in the image')
    dol_at = align(edge)
    fst_at = dol_at + align(len(dol))
    data_at = fst_at + align(total)
    fst += struct.pack('>3I', len(disc.names), data_at, DATA) + names

    shutil.copyfile(source, target)
    with open(target, 'r+b') as f:
        for where, what in ((dol_at, dol), (fst_at, fst), (data_at, b'\0' * DATA),
                            (0x420, struct.pack('>4I', dol_at, fst_at, len(fst), len(fst)))):
            f.seek(where)
            f.write(what)
    print(f'{target}: DOL at {dol_at:#x}, {NAME} at {data_at:#x}')


def records(path):
    """A port log as lockstep_hook.c's records."""
    out, states = [], {}
    for line in open(path, errors='replace'):
        w = line.split()
        if not w or w[0] not in ('PAD', 'SCENE', 'STATE', 'PLAYER') or not line.endswith('\n'):
            continue
        read = int(w[1])
        if w[0] == 'PAD':
            buttons, sx, sy, cx, cy, l, r = [int(w[2], 16)] + [int(x) & 255 for x in w[3:9]]
            v = [buttons << 16 | sx << 8 | sy, cx << 24 | cy << 16 | l << 8 | r]
            out.append([PAD, read, *v])
        elif w[0] == 'SCENE':
            out.append([SCENE, read, *(int(x) for x in w[2:5]), None])
        elif w[0] == 'STATE':
            states[read] = [STATE, read, int(w[3], 16), int(w[5]), int(w[6], 16), 0]
            out.append(states[read])
            if out[-2][0] == SCENE and out[-2][5] is None:
                out[-2][5] = states[read][2]
        else:
            i = int(w[2])
            states[read][5] |= 1 << i
            out.append([PLAYER | i << 16, read, *(int(w[k], 16) for k in (4, 5, 6)), *(int(w[k]) for k in (8, 10, 12))])
    if not any(r[0] == SCENE for r in out):
        raise SystemExit(f'{path}: no SCENE lines (was sd:/fsa/record there?)')
    while out[-1][0] == SCENE and out[-1][5] is None:
        out.pop()  # cut off before its first state
    return b''.join(struct.pack('>8I', *(r + [0] * (8 - len(r)))) for r in out)


def put(image, log=None):
    data = records(log) if log else b''
    with open(image, 'r+b') as f:
        found = Disc(f).find(NAME)
        if not found:
            raise SystemExit(f'{image}: not patched')
        start, size = found
        blob = MAGIC + data + b'\0' * 32 if data else b'\0' * 64
        if len(blob) > size:
            raise SystemExit(f'{log}: {len(blob)} bytes of records, room for {size}')
        f.seek(start)
        f.write(blob)
    print(f'{image}: {len(data) // 32} records')


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == 'patch':
        patch(*sys.argv[2:])
    elif len(sys.argv) in (3, 4) and sys.argv[1] == 'put':
        put(*sys.argv[2:])
    else:
        sys.exit(__doc__)
