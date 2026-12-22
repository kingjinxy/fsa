# What a Wii link still lacks (2026-12-22)

Build: USA `G4SE01`. All 528 game units and all 200 JSystem files `configure.py` builds compile with devkitPPC.
**4868 undefined names, 90 unresolved: 73 C and 17 C++.** Nothing has been linked.

```sh
tools/wii_compile_check.sh out
python3 -I tools/wii_unresolved.py out out/jsystem out/srcjsystem out/shim --out out/unresolved
```

## C (73)

| Area | n | What | Plan |
|---|---|---|---|
| `lbl_`/`fn_` and other data | ~50 | owned by split units with no source here | from the dtk splits in the real link |
| OS | 14 | scheduler lock, arenas, heaps, contexts, stack pointer, error handler | `WII_OS_SHIM.md` "Not done" |
| GX | 2 | `GXDrawSphere1`, `GXSetZScaleOffset` | need GX internals |
| GD | 7 | display-list builder | compile Dolphin's `GD*.c` |
| GBA | 6 | `GBAInit/Reset/GetStatus/Read/Write/JoyBoot` | per-slot backends (`DS_CLIENT_DESIGN.md`) |
| DSP | 8 | `__DSP_*` task functions, `DSP_CreateMap2` (needs `extern "C"`) | from `libs/sdk` or libogc's DSP layer; check task semantics |
| AR / ARQ | 5 | ARAM | stand-in in MEM2 |
| MSL | 2 | `__files`, `__lower_map` | newlib equivalents differ; resolve at the call sites |

## C++ (17)

| Names | Cause |
|---|---|
| `DsetupTable`, `DsyncFrame2`, `DspFinishWork`, `DsetMixerLevel`, `DSPReleaseHalt2`, `DspBoot` | C functions declared without `extern "C"` on the C++ side |
| `JASGlobalInstance<JAUSoundTable/SectionHeap/SoundNameTable>::sInstance` | GCC does not emit these three; needs a definition |
| `JASWaveBank::isLoading`, `JKRThreadSwitch::draw` and destructor, `JSUOutputStream::_0C`, `JKRFileCache::getDvdPathName`, `JMessage::data::ga4cSignature*` | units not in the build, or MWCC emits them where GCC does not; not looked at |

## Not covered by this list

- Only names the objects reference. Duplicate definitions and weak-symbol problems will show up at link time.
- The `AT_ADDRESS` symbols no unit uses, and the TRK and MSL sources under `src/`.
- Whether the shims and GCC-built code behave like the originals. GCC's floating-point contraction may differ from
  MWCC's (`-fp_contract off` files are GXDraw/GXPixel/GXTransform and the two `src/JSystem` units, the latter
  compiled with `-ffp-contract=off`); float comparisons so far: the video decoder (`tests/wii_thp`) and the 12
  math/pad/GX stand-ins that exist in `main.dol` (`tests/wii_math`). `c_guMtxConcat`, `c_guMtxInvXpose`,
  `PSMTXQuat`, `guLookAt`, `guPerspective` have no original in the binary to compare with.
- Headers may hold other placeholder code for non-MWCC compilers, like the `__frsqrte` one fixed in `msl_include/math.h`.
- `-fno-access-control` is set for C++ (MWCC accepts private `operator new` use in JAudio).
