#!/usr/bin/env python3
"""Compare the Dolphin and libogc prototypes of every pair in
include/wii/dolphin_compat_names.h. Text comparison after a small type
normalisation: a hint, not a compiler. Prints pairs whose return type or
parameter list differ."""
import glob, os, re, sys

LIBOGC = '/opt/devkitpro/libogc/include'
DOLPHIN = 'libs/sdk/include/dolphin'

def strip(t):
    t = re.sub(r'/\*.*?\*/', ' ', t, flags=re.S)
    t = re.sub(r'//[^\n]*', ' ', t)
    t = re.sub(r'^\s*#[^\n]*(\\\n[^\n]*)*', ' ', t, flags=re.M)
    return t

PROTO = re.compile(r'([A-Za-z_][\w \t\*]*?)\b(\w+)\s*\(([^()]*(?:\([^()]*\)[^()]*)*)\)\s*;')
def protos(root):
    out = {}
    for p in glob.glob(root + '/**/*.h', recursive=True):
        t = strip(open(p, errors='ignore').read())
        t = re.sub(r'\b(MK_INLINE|static|inline|extern|AT_ADDRESS)\b', ' ', t)
        for m in PROTO.finditer(t):
            out.setdefault(m.group(2), (m.group(1), m.group(3), p))
    return out

ALIAS = {'BOOL': 'u32', 'bool': 'u32', 'u8': 'u8', 'uint8_t': 'u8', 'unsigned char': 'u8',
         'u16': 'u16', 'uint16_t': 'u16', 'unsigned short': 'u16', 'u32': 'u32', 'uint32_t': 'u32',
         'unsigned int': 'u32', 'unsigned long': 'u32', 's32': 's32', 'int32_t': 's32', 'int': 's32',
         'long': 's32', 's16': 's16', 'short': 's16', 's8': 's8', 'char': 's8', 'f32': 'f32', 'float': 'f32',
         'u64': 'u64', 's64': 's64', 'f64': 'f64', 'double': 'f64', 'void': 'void',
         'Mtx': 'mtx', 'Mtx34': 'mtx', 'Mtx44': 'mtx44', 'Vec': 'Vec', 'guVector': 'Vec', 'Mtx34_t': 'mtx'}

def norm(ty):
    ty = re.sub(r'\b(const|struct|enum|volatile|register)\b', ' ', ty)
    ptr = ty.count('*') + ty.count('[')
    ty = re.sub(r'[\*\[\]]', ' ', ty).split()
    if len(ty) > 1 and ty[-1] not in ALIAS and not re.fullmatch(r'u?(int|char|short|long)', ty[-1]):
        ty = ty[:-1]  # drop a parameter name
    ty = ' '.join(ty)
    return ALIAS.get(ty, ty) + '*' * ptr

def sig(ret, params):
    ps = [p.strip() for p in params.split(',')] if params.strip() not in ('', 'void') else []
    return norm(ret), [norm(p) for p in ps]

INTS = {'u8', 's8', 'u16', 's16', 'u32', 's32'}

def cls(ty):
    if ty.endswith('*'):
        return 'ptr'
    if ty in INTS:
        return 'int'
    if ty in ('f32', 'f64', 'u64', 's64', 'void', 'mtx', 'mtx44', 'Vec'):
        return ty
    return 'int'  # a bare enum or typedef name: an integer or a callback pointer

def level(da, db):
    """0 same, 1 integer widths or names differ, 2 pointers to different types, 3 real mismatch."""
    if da == db:
        return 0, ''
    if len(da[1]) != len(db[1]):
        return 3, 'parameter count'
    worst, why = 1, 'integer type / name'
    pairs = [(da[0], db[0], 'return')] + [(x, y, f'arg {i + 1}') for i, (x, y) in enumerate(zip(da[1], db[1]))]
    for x, y, where in pairs:
        if x == y:
            continue
        cx, cy = cls(x), cls(y)
        if cx != cy:
            return 3, f'{where}: {x} vs {y}'
        if cx == 'ptr':
            worst, why = max(worst, 2), f'{where}: {x} vs {y}'
    return worst, why

dol, ogc = protos(DOLPHIN), protos(LIBOGC)
pairs = re.findall(r'#define (\w+) (\w+)', open('include/wii/dolphin_compat_names.h').read())
res = {0: [], 1: [], 2: [], 3: []}
missing = []
for a, b in pairs:
    if a not in dol or b not in ogc:
        missing.append(a)
        continue
    da, db = sig(dol[a][0], dol[a][1]), sig(ogc[b][0], ogc[b][1])
    lv, why = level(da, db)
    res[lv].append((a, b, why, da, db))
names = {0: 'identical', 1: 'only integer widths or type names differ', 2: 'pointer to a different type (check layout)', 3: 'real mismatch'}
for lv in (3, 2):
    print(f'== {names[lv]} ({len(res[lv])})')
    for a, b, why, da, db in res[lv]:
        print(f'{a} -> {b}: {why}\n   dolphin: {da[0]} ({", ".join(da[1])})\n   libogc : {db[0]} ({", ".join(db[1])})')
print('== summary: ' + ', '.join(f'{len(res[l])} {names[l]}' for l in res) + f', {len(missing)} not found in a header')
print('not found: ' + ' '.join(missing))
