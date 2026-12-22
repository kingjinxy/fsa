# What a Wii link still lacks (2026-12-22)

Build: USA `G4SE01`. All 528 game units and all 200 JSystem files `configure.py` builds compile with devkitPPC.
**4849 undefined names, 138 unresolved: 121 C and 17 C++.** Nothing has been linked.

```sh
tools/wii_compile_check.sh out
python3 -I tools/wii_unresolved.py out out/jsystem out/srcjsystem out/shim --out out/unresolved
```

## C (121)

| Area | n | What | Plan |
|---|---|---|---|
| `lbl_`/`fn_` and other data | ~50 | owned by split units with no source here | from the dtk splits in the real link |
| DVD | 15 | the disc file API | the largest piece: files from SD/USB. Not started |
| OS | 14 | scheduler lock, arenas, heaps, contexts, stack pointer, error handler | `WII_OS_SHIM.md` "Not done" |
| GX | 8 | `GXCallDisplayList` (rename), `GXGetScissor`, `GXGetNumXfbLines`, `GXSaveCPUFifo`, render-mode tables, `GXDrawSphere1`, `GXSetZScaleOffset` | renames, small shims; last two need GX internals |
| GD | 7 | display-list builder | compile Dolphin's `GD*.c` |
| GBA | 6 | `GBAInit/Reset/GetStatus/Read/Write/JoyBoot` | per-slot backends (`DS_CLIENT_DESIGN.md`) |
| DSP | ~12 | mailbox calls, `__DSP_*` task functions, `DSP_CreateMap2` | from `libs/sdk` or libogc's DSP layer; check task semantics |
| AR / ARQ | 5 | ARAM | stand-in in MEM2 |
| VI | 5 | frame buffers, retrace count, TV format | renames and a retrace counter |
| Math, cache, PAD, PPC | ~15 | `C_MTX*`, `PSMTX*`, `PSVECNormalize`, `DC*`, `PAD*`, `PPC*` | renames and small shims; `PSMTXQuat` and `MultVecArraySR` need bodies |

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
  compiled with `-ffp-contract=off`); a float-heavy comparison has only been done for the video decoder.
- `-fno-access-control` is set for C++ (MWCC accepts private `operator new` use in JAudio).
