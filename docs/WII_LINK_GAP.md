# What a Wii link still lacks (2026-12-22)

Build: USA `G4SE01`. **No unresolved names** (4907 undefined across 757 objects, all provided by an object, a library, a
rename or a linker-script symbol). This is a by-name check: nothing has been linked.

```sh
tools/wii_compile_check.sh out
python3 -I tools/wii_unresolved.py out out/jsystem out/srcjsystem out/shim --out out/unresolved
```

Next: apply the renames to the objects, write the startup code, link.

## Not covered by this list

- **The rename header is not applied when compiling.** The analysis counts a renamed function as resolved, but the objects
  still use the Dolphin names. The real link needs `dolphin_compat_names.h` applied to them (`objcopy --redefine-syms`).

- Only names the objects reference. Duplicate definitions and weak-symbol problems will show up at link time.
- The `AT_ADDRESS` symbols no unit uses, and the TRK and MSL sources under `src/`.
- Whether the shims and GCC-built code behave like the originals. GCC's floating-point contraction may differ from
  MWCC's (`-fp_contract off` files are GXDraw/GXPixel/GXTransform and the two `src/JSystem` units, the latter
  compiled with `-ffp-contract=off`); float comparisons so far: the video decoder (`tests/wii_thp`) and the 12
  math/pad/GX stand-ins that exist in `main.dol` (`tests/wii_math`). `c_guMtxConcat`, `c_guMtxInvXpose`,
  `PSMTXQuat`, `guLookAt`, `guPerspective` have no original in the binary to compare with.
- Headers may hold other placeholder code for non-MWCC compilers, like the `__frsqrte` one fixed in `msl_include/math.h`.
- `-fno-access-control` is set for C++ (MWCC accepts private `operator new` use in JAudio).
