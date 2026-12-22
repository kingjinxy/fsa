#!/usr/bin/env python3
"""What a Wii link of the compiled objects would still lack.
  tools/wii_unresolved.py OBJDIR [OBJDIR...] [--out DIR]
Objects: tools/wii_compile_check.sh output, JSystem objects, the src/wii shims. A symbol is provided if
an object defines it, a devkitPPC/libogc library does, or include/wii/dolphin_compat_names.h renames it
to one that does, or src/wii/hw_symbols.ld defines it. Prints counts and the C names by area; --out
writes unresolved_c.txt and unresolved_cxx.txt (demangled)."""
import glob, os, re, subprocess, sys, collections
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
PPC, PRO = os.environ['DEVKITPPC'], os.environ['DEVKITPRO']
NM = PPC + '/bin/powerpc-eabi-nm'
def nm(files, flag):
    out = set()
    for i in range(0, len(files), 200):
        for l in subprocess.run([NM, flag] + files[i:i + 200], capture_output=True, text=True).stdout.splitlines():
            f = l.split()
            if flag == '-u' and len(f) == 2 and f[0] == 'U': out.add(f[1])
            if flag == '--defined-only' and len(f) == 3 and f[1] not in 'Nn': out.add(f[2])
    return out
args = [a for a in sys.argv[1:] if not a.startswith('--')]
outdir = sys.argv[sys.argv.index('--out') + 1] if '--out' in sys.argv else None
if outdir: args.remove(outdir)
objs = [o for d in args for o in glob.glob(d + '/*.o')]
und, dfn = nm(objs, '-u'), nm(objs, '--defined-only')
libs = glob.glob(PPC + '/powerpc-eabi/lib/*.a') + glob.glob(PRO + '/libogc/lib/wii/*.a') + glob.glob(PRO + '/portlibs/ppc/lib/*.a') \
       + glob.glob(PPC + '/lib/gcc/powerpc-eabi/*/*.a')
lib = set()
for l in libs: lib |= nm([l], '--defined-only')
ren = {m[1]: m[2] for l in open(R + '/include/wii/dolphin_compat_names.h') if (m := re.match(r'#define\s+(\w+)\s+(\w+)', l))}
ld = set(re.findall(r'PROVIDE\((\w+)', open(R + '/src/wii/hw_symbols.ld').read()))
miss = sorted(s for s in und if s not in dfn and s not in lib and s not in ld and not (ren.get(s) in lib))
cxx = [s for s in miss if s.startswith('_Z')]
c = [s for s in miss if not s.startswith('_Z')]
print(f'{len(objs)} objects: {len(und)} undefined names, {len(miss)} unresolved ({len(c)} C, {len(cxx)} C++)')
area = collections.defaultdict(list)
for s in c:
    area[next((p for p in ('lbl_', 'fn_', 'j3d', 'DVD', 'CARD', 'ARQ', 'AR', 'DSP', 'GBA', 'OS', 'GX', 'GD', 'VI', 'PAD', 'DC', 'C_', 'PS', 'THP', 'JAS', 'JUT') if s.startswith(p)), 'other')].append(s)
for k, v in sorted(area.items(), key=lambda x: -len(x[1])): print(f'  {k:6} {len(v):3}  ' + ' '.join(v)[:150])
if outdir:
    os.makedirs(outdir, exist_ok=True)
    open(outdir + '/unresolved_c.txt', 'w').write('\n'.join(c) + '\n')
    dem = subprocess.run([PPC + '/bin/powerpc-eabi-c++filt'], input='\n'.join(cxx), capture_output=True, text=True).stdout
    open(outdir + '/unresolved_cxx.txt', 'w').write(dem)
