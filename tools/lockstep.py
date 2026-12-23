#!/usr/bin/env python3
"""Drive the original game (USA G4SE01, in Dolphin) with the Wii port's controller 1 inputs and report
where the two states drift apart.

    python3 tools/lockstep.py log.txt          # the port's log of a run with sd:/fsa/record
    python3 tools/lockstep.py --wii 192.168.x.y   # or follow the Wii live (also needs sd:/fsa/netlog):
                                                  # start this first, then the game

The original is stopped through Dolphin's GDB stub at every pad read. Inputs are matched by scene
(mode, stage, level) and pad reads since it began, so different load times don't shift them. Each scene starts from the port's random seed. Both
runs must start from power-on with no save file. The port's side is log_state() in src/wii/diag.c."""
import argparse, os, re, socket, struct, subprocess, sys, tempfile, threading, time

import harness_dolphin as h

PORT = 2159
NET_PORT = 4405  # src/wii/diag.c


class Log:
    """The port's log, whole or as it arrives: segs, one per scene ({scene, start, end once the next
    began, state: {offset: [lines]}}), and pads. Everything up to read `horizon` is here."""

    def __init__(self):
        self.segs, self.pads, self.last, self.done = [], [], 0, False

    def feed(self, line):
        w = line.split()
        if not w or w[0] not in ('PAD', 'SCENE', 'STATE', 'PLAYER') or not line.endswith('\n'):
            return
        n = int(w[1])
        if w[0] == 'PAD':
            self.pads.append((n, int(w[2], 16), [int(x) for x in w[3:9]]))
        elif w[0] == 'SCENE':
            if self.segs:
                self.segs[-1]['end'] = n
            self.segs.append({'scene': tuple(int(x) for x in w[2:5]), 'start': n, 'state': {}})
        elif self.segs:
            self.segs[-1]['state'].setdefault(n - self.segs[-1]['start'], []).append(' '.join([w[0]] + w[2:]))
        self.last = max(self.last, n)

    @property
    def horizon(self):
        return self.last if self.done else self.last - 1  # more lines of the last read may be coming

    def finish(self):
        if self.segs:
            self.segs[-1]['end'] = self.last + 1
        self.done = True

    def wait(self, ready):
        while not ready() and not self.done:
            time.sleep(0.05)


def from_file(path):
    log = Log()
    for line in open(path, errors='replace'):
        log.feed(line)
    log.finish()
    if not log.segs:
        raise SystemExit('lockstep: no SCENE lines in the log (was sd:/fsa/record there?)')
    return log


def from_wii(host, save):
    """Follow the running port (sd:/fsa/netlog); what arrives is also kept in `save`."""
    print(f'waiting for the Wii at {host}:{NET_PORT}: start the game now', flush=True)
    while True:
        try:
            s = socket.create_connection((host, NET_PORT), timeout=2)
            break
        except OSError:
            time.sleep(1)
    s.settimeout(None)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)  # notices a console that stopped without closing
    for option, value in ((socket.TCP_KEEPIDLE, 3), (socket.TCP_KEEPINTVL, 2), (socket.TCP_KEEPCNT, 3)):
        s.setsockopt(socket.IPPROTO_TCP, option, value)
    stream = s.makefile('r', errors='replace', newline='\n')
    first = stream.readline()
    if 'starting the game' not in first:
        raise SystemExit('lockstep: the start of the log is gone; restart the game and connect sooner')
    log = Log()

    def reader():
        with open(save, 'w') as f:
            f.write(first)
            try:
                for line in stream:
                    f.write(line)
                    f.flush()
                    log.feed(line)
            except OSError:
                pass
        log.finish()
        print('the Wii closed the connection', flush=True)

    threading.Thread(target=reader, daemon=True).start()
    return log


class Gdb:
    def __init__(self):
        for _ in range(100):
            try:
                self.s = socket.create_connection(('127.0.0.1', PORT))
                break
            except OSError:
                time.sleep(0.2)
        else:
            raise SystemExit('lockstep: Dolphin did not open its GDB port')
        self.s.settimeout(60)
        self.buf, self.ack = b'', b''

    def cmd(self, c):
        # the last reply's ack goes with the next command: sent alone it stalls on TCP
        self.s.sendall(self.ack + b'$' + c.encode() + b'#%02x' % (sum(c.encode()) & 255))
        while True:
            i = self.buf.find(b'$')
            j = self.buf.find(b'#', i + 1)
            if i >= 0 and j >= 0 and len(self.buf) >= j + 3:
                reply, self.buf, self.ack = self.buf[i + 1:j], self.buf[j + 3:], b'+'
                return reply.decode()
            # Dolphin writes the ack and the reply apart; a delayed TCP ack here costs 40 ms each time
            self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_QUICKACK, 1)
            data = self.s.recv(4096)
            if not data:
                raise SystemExit('lockstep: Dolphin closed the connection')
            self.buf += data

    def read(self, addr, size=4):
        return bytes.fromhex(self.cmd(f'm{addr:x},{size:x}'))

    def word(self, addr):
        return struct.unpack('>I', self.read(addr))[0]

    def write(self, addr, data):
        assert self.cmd(f'M{addr:x},{len(data):x}:{data.hex()}') == 'OK'


class Game:
    def __init__(self, gdb, syms):
        self.g = gdb
        self.root = h.sym(syms, 'gGameRoot_8053AAF8')
        self.state = h.sym(syms, 'lbl_80529DEC')
        self.players = h.sym(syms, 'gPlayerManager_8053AC90')

    def scene(self):
        root = self.g.word(self.root)
        if not root:
            return None
        return self.g.word(root + 0x4c), self.g.word(self.state + 0x118), self.g.word(self.state + 0x11c)

    def lines(self):
        """log_state()'s lines, without the read number."""
        g = self.g
        root = g.word(self.root)
        sub = g.word(root + 4)
        actors = g.word(sub + 8) if sub else 0
        count, digest = 0, 2166136261
        if actors:
            for i, a in enumerate(struct.unpack('>1024I', g.read(actors + 8, 0x1000))):
                if not a:
                    continue
                words = (i, g.word(a + 0x1a0)) + struct.unpack('>3I', g.read(a + 0xc, 12)) + (g.word(a + 0x108),)
                for v in words:
                    digest = ((digest ^ v) * 16777619) & 0xFFFFFFFF
                count += 1
        out = [f'STATE seed {g.word(root + 0xb4):08x} actors {count} {digest:08x}']
        manager = g.word(self.players)
        for i in range(4):
            p = g.word(manager + 4 + 4 * i) if manager else 0
            if p:
                x, y, z = struct.unpack('>3I', g.read(p + 8, 12))
                out.append(f'PLAYER {i} pos {x:08x} {y:08x} {z:08x} state {g.word(p + 0x1240)} '
                           f'life {g.word(p + 0xbfc)} layer {g.word(p + 0x3b4)}')
        return out


def pretty(line):
    """Positions back to floats, for reading."""
    return re.sub(r'pos (\w{8}) (\w{8}) (\w{8})',
                  lambda m: 'pos ' + ' '.join(f'{struct.unpack(">f", bytes.fromhex(x))[0]:.4f}' for x in m.groups()), line)


def draws_apart(port, original):
    """How many random numbers (TRandom_fast_) lie between two seeds: + original is ahead."""
    for sign, a, b in ((1, port, original), (-1, original, port)):
        for n in range(1, 100001):
            a = (a * 0x19660D + 0x3C6EF35F) & 0xFFFFFFFF
            if a == b:
                return f'{sign * n:+d} draws'
    return 'more than 100000 draws'


def run(game, gdb, log, hooks, keep):
    segs, pads = log.segs, log.pads
    hook, mode_hook, pad_addr = hooks
    for a in (hook, mode_hook):
        assert gdb.cmd(f'Z0,{a:x},4') == 'OK'
    time.sleep(3)  # a continue sent while Dolphin is still starting is lost
    n, seg, anchor, pi, pad, drifts, t0 = 0, -1, 0, 0, (0, [0] * 6), 0, time.time()
    while True:
        gdb.cmd('c')
        pc = int(gdb.cmd('p40'), 16)
        if pc == mode_hook:
            if int(gdb.cmd('p4'), 16) == 7:  # r4: the mode being created
                root = int(gdb.cmd('p3'), 16)  # r3: this
                gdb.write(root + 0xb4, struct.pack('>I', 12345))
            continue
        n += 1
        scene = game.scene()
        if scene is not None and (seg < 0 or scene != segs[seg]['scene']):
            if seg >= 0:
                print(f'  scene {segs[seg]["scene"]}: {n - anchor} reads, port {segs[seg]["end"] - segs[seg]["start"]}',
                      flush=True)
            # the port may not have got there yet; give it 600 reads more than the original took
            limit = segs[seg]['start'] + n - anchor + 600 if seg >= 0 else 600
            seg, anchor = seg + 1, n
            log.wait(lambda: len(segs) > seg and log.horizon >= segs[seg]['start'] or
                     len(segs) <= seg and log.horizon > limit)
            if seg == len(segs):
                print(f'DRIFT read {n}: original enters scene {scene} (mode, stage, level); the port never left the last one')
                drifts += 1
                break
            if scene != segs[seg]['scene']:
                print(f'DRIFT read {n}: original enters scene {scene}, port {segs[seg]["scene"]} (mode, stage, level)')
                return 1
        if scene is not None and n == anchor:
            # Loads take different numbers of frames and each draws a random number, so start every
            # scene from the port's seed; differences after that are the game's own.
            seed = int(segs[seg]['state'][0][0].split()[2], 16)
            at = game.g.word(game.root) + 0xb4
            if game.g.word(at) != seed:
                print('  seed was ' + draws_apart(seed, game.g.word(at)) + ' on entry; set to the port\'s', flush=True)
                gdb.write(at, struct.pack('>I', seed))
        # the port's read that matches this one; before the first scene, the same number
        port = n if seg < 0 else segs[seg]['start'] + n - anchor
        log.wait(lambda: log.horizon >= port or seg >= 0 and 'end' in segs[seg])
        if seg >= 0 and port >= segs[seg].get('end', port + 1):
            if log.done and seg == len(segs) - 1:
                break
            current = (0, [0] * 6)  # the original stays longer: let go of the controller
        else:
            while pi < len(pads) and pads[pi][0] <= port:
                pad = pads[pi][1:]
                pi += 1
            current = pad
        buttons, (sx, sy, cx, cy, l, r) = current
        first = struct.pack('>HbbbbBBBBbx', buttons, sx, sy, cx, cy, l, r, 0, 0, 0)
        gdb.write(pad_addr, first + struct.pack('>HbbbbBBBBbx', 0, 0, 0, 0, 0, 0, 0, 0, 0, -1) * 3)
        want = segs[seg]['state'].get(n - anchor) if seg >= 0 else None
        if want:
            got = game.lines()
            if got != want:
                print(f'DRIFT read {n} (port read {port}), scene {scene}, {n - anchor} reads in:')
                for line in want:
                    if line not in got:
                        print('  port     ' + pretty(line))
                for line in got:
                    if line not in want:
                        print('  original ' + pretty(line))
                seeds = [int(x[0].split()[2], 16) for x in (want, got)]
                if seeds[0] != seeds[1]:
                    print('  seed: original is ' + draws_apart(*seeds))
                drifts += 1
                if drifts >= keep:
                    return 1
        if n % 600 == 0:
            print(f'  read {n}, {n / (time.time() - t0):.0f}/s, port {log.horizon - port} reads ahead', flush=True)
    print(f'{n} reads, {drifts} differences')
    return 1 if drifts else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('log', nargs='?')
    ap.add_argument('--wii', metavar='IP', help='follow a running port over the network instead')
    ap.add_argument('--save', default='wii_run.log', help='where --wii keeps what it receives')
    ap.add_argument('--keep', type=int, default=1, help='differences to report before stopping')
    args = ap.parse_args()
    if bool(args.log) == bool(args.wii):
        ap.error('give a log file or --wii IP')
    syms = h.load_symbols(h.A_SYMS)
    hooks = (h.find_hook(h.A_DOL, syms), h.sym(syms, 'createModeScreen_80135020__17GameRoot_8049EF20Fl'),
             h.sym(syms, 'mPadStatus__10JUTGamePad'))
    with tempfile.TemporaryDirectory() as user:  # fresh: an empty memory card
        os.makedirs(user + '/Config')
        ini = h.DOLPHIN_INI.replace('GFXBackend = OGL', 'GFXBackend = Null')
        ini = ini.replace('FastDiscSpeed = False', 'FastDiscSpeed = True')
        ini = ini.replace('[Interface]', f'[Interface]\nDebugModeEnabled = True') + f'[General]\nGDBPort = {PORT}\n'
        open(user + '/Config/Dolphin.ini', 'w').write(ini)
        open(user + '/Config/GCPadNew.ini', 'w').write(h.GCPAD_INI)
        dolphin = subprocess.Popen(
            ['systemd-run', '--user', '--scope', '-q', '-p', 'MemoryMax=2500M', '-p', 'MemorySwapMax=0',
             'dolphin-emu-nogui', '-u', user, '-p', 'headless', '-e', h.A_DOL],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            gdb = Gdb()
            log = from_wii(args.wii, args.save) if args.wii else from_file(args.log)
            return run(Game(gdb, syms), gdb, log, hooks, args.keep)
        finally:
            dolphin.kill()
            dolphin.wait()


if __name__ == '__main__':
    sys.exit(main())
