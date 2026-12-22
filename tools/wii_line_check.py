#!/usr/bin/env python3
"""Port edits must not move __LINE__: asserts compile it into Matching units.
Compares every changed libs/, src/, include/ file with the `matching` branch, line number by line number
(honouring #line).  --fix inserts `#line` after the hunks that shifted them."""
import difflib, re, subprocess, sys
USES = re.compile(rb'__LINE__|\b(JUT_\w+|ASSERT\w*|OSPanic|OSError)\s*\(')
def virtual(lines):
    out, n = [], 1
    for l in lines:
        out.append(n)
        m = re.match(rb'\s*#\s*line\s+(\d+)', l)
        n = int(m[1]) if m else n + 1
    return out
def macro_lines(lines):
    """Lines of #define bodies: a __LINE__ there expands where the macro is used."""
    out, inside = set(), False
    for i, l in enumerate(lines):
        inside = inside or l.lstrip().startswith(b'#define')
        if inside:
            out.add(i)
        inside = inside and l.rstrip().endswith(b'\\')
    return out
def moved(old, new):
    skip = macro_lines(old)
    skip |= {i for i, l in enumerate(old) if l.startswith(b"void OSPanic")}  # a declaration, not a use
    sm = difflib.SequenceMatcher(None, old, new, autojunk=False)
    vo, vn = virtual(old), virtual(new)
    for i, j, size in sm.get_matching_blocks():
        for k in range(size):
            if vo[i + k] != vn[j + k] and USES.search(old[i + k]) and i + k not in skip:
                return j, vo[i], old[i + k]
def main():
    files = subprocess.run(['git', 'diff', '--name-only', '--diff-filter=M', 'matching', '--', 'libs', 'src', 'include'],
                           capture_output=True, text=True).stdout.split()
    bad = 0
    for f in files:
        old = subprocess.run(['git', 'show', 'matching:' + f], capture_output=True).stdout.split(b'\n')
        new = open(f, 'rb').read().split(b'\n')
        for _ in range(100):
            hit = moved(old, new)
            if not hit or '--fix' not in sys.argv:
                break
            j, num, _line = hit  # j: first new line of the unchanged run that holds the moved use
            eol = b'\r' if new[j - 1].endswith(b'\r') else b''
            new.insert(j, b'#line %d' % num + eol)
        if '--fix' in sys.argv:
            open(f, 'wb').write(b'\n'.join(new))
        if f.endswith('.h') and sum(l.startswith(b'#line') for l in new) > sum(l.startswith(b'#line') for l in old):
            bad += 1  # MWCC emits the functions of such a header in another order: the unit stops matching
            print(f'{f}: #line added to a header')
        if hit := moved(old, new):
            bad += 1
            print(f'{f}: line number of `{hit[2].strip().decode(errors="replace")[:60]}` moved')
    print(f'{len(files)} changed files, {bad} with moved __LINE__ uses')
    sys.exit(bad > 0)
main()
