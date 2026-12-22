# What a Wii link still lacks (2026-12-22)

Build: USA `G4SE01`. Measured by `tools/wii_unresolved.py` over the objects of `tools/wii_compile_check.sh`
(506 of 528 game units), the JSystem units that compile (`libs/jsystem` 175 of 210 with the SDK include
roots the real build uses; `src/JSystem` 6 of 11) and the `src/wii` shims, against libogc, newlib, libstdc++,
libgcc, libfat, the rename header and `hw_symbols.ld`. Nothing was linked.

**4548 undefined names, 614 unresolved: 140 C and 474 C++.**

## C++ (474): almost all follow from units that don't compile yet

By class: `Player` 108 (`player_8026FC20`, `jump to case label`), `JMessage` 39, `JASTrack` 30, `AudioMgr` 27,
`JASDsp` 25, `JKRArchive` 14, `JUTResFont` 13, `JASGlobalInstance` 11, `J3D*` ~35, `JPA*` ~12, `J2D*` 13 and a
tail. These are defined by the 24 game units and ~40 JSystem units that fail to compile (first errors:
`jump to case label` 22 JSystem + 18 game, `variable or field declared void` 7, `dependent-name ... parsed as
non-type` 6 JASMemPool-style, `inaccessible` 2, `Dolphin/mtx.h` not found 2 (a case-sensitive include), 5 others).
Fixing those (mostly braces around `case` bodies, a few `typename`/`this->`) closes the C++ side; it isn't
a missing-library problem.

## C (140)

| Area | n | What | Plan |
|---|---|---|---|
| Data owned by units not built here | ~65 | `lbl_` 39, `fn_` 4, `j3dDefault*` 19, `j3dSys`, `JASDram`, `JUTResFONT_Ascfont_fix12`, `gAudioMgr_8053AF80` | resolve when their units compile; `lbl_`/`fn_` come from the dtk splits in the real link |
| Rename (same arguments; check each) | ~10 | `GXCallDisplayList`→`GX_CallDispList`, `VISetNextFrameBuffer`/`VIGet{Current,Next}FrameBuffer`→`VIDEO_*Framebuffer`, `C_MTXConcat`→`c_guMtxConcat`, `C_MTXInvXpose`→`c_guMtxInvXpose`, `C_MTXLookAt`→`guLookAt`, `C_MTXPerspective`→`guPerspective`, `PSVECNormalize`→`ps_guVecNormalize`; `PSMTXMultVecArraySR` has no counterpart (ps array form) | add to `EXTRA` in `tools/wii_compat_map.py` after reading both prototypes |
| Small shims | ~20 | `DCInvalidateRange`, `DCStoreRangeNoSync` (libogc's are inlines), `VIGetRetraceCount` (no libogc equivalent: count in a post-retrace callback), `GXGetNumXfbLines`, `GXSaveCPUFifo`, `DSPCheck/ReadMailFromDSP`, `PADClampCircle`, `PADSetAnalogMode`, `PPCMfmsr/Mtmsr/Sync` (inlines in tuxedo), `__OSFpscrEnableBits`, `__float_epsilon`/`__float_max`, `__files` (MSL), `GXNtsc480Int`/`IntDf` (render-mode tables) | `sdk_shim.c` from the decomp's own bodies (`libs/sdk`, `libs/sdk_gx`) |
| OS | 12 | `OSDisable/EnableScheduler`, `OSGetArenaHi/Lo`, `OSSetArenaHi/Lo` (libogc: `SYS_Get/SetArena1*`), `OSInitAlloc`, `OSGetCurrentContext`, `OSFillFPUContext`, `OSGetStackPointer`, `OSSetErrorHandler`, `OSSetSwitchThreadCallback` | already listed under "Not done" in `WII_OS_SHIM.md` (scheduler lock, heaps, contexts, error handler) |
| GD | 7 | the Dolphin display-list builder (`GDInitGDLObj`, `GDSetArray`, ...) | plain C writing to a buffer: compile Dolphin's own `GD*.c`, no hardware access |
| GX internals | 2 | `GXDrawSphere1`, `GXSetZScaleOffset` | open since the SDK gap pass (raw FIFO / BP / XF writes) |
| DVD | 14 | `DVDInit/Open/Close/ReadPrio/ReadAsyncPrio/OpenDir/ReadDir/CloseDir/FastOpen/ConvertPathToEntrynum/GetDriveStatus/CheckDisk/GetCurrentDiskID/GetCommandBlockStatus` | the largest piece: the game's files read from SD/USB. Plan says never a plain rename. Not started |
| AR / ARQ | 5 | `ARInit/ARAlloc/ARGetSize`, `ARQInit`, `ARQPostRequest` (ARAM in MEM2) | not started |
| GBA | 6 | `GBAInit/Reset/GetStatus/Read/Write/JoyBoot` | per-slot backends: SI for a GBA, Wi-Fi for a DS (`DS_CLIENT_DESIGN.md`); not started |

## Not covered by this list

It only sees what the compiled objects reference by name. Not yet checked: the remaining ~42 `AT_ADDRESS`
symbols (no unit uses them), JSystem units that failed (their own references are missing), the TRK and MSL
sources under `src/` (not compiled here), the extracted blobs and assets the build generates
(`msg_data.inc`, fonts), and whether the shims behave like the SDK in the paths the game takes (most are
unrun). A real link will also hit duplicate definitions between the JSystem `libs/` and `src/` copies and
the weak-symbol rules; none were looked at.

## Next

1. The 18 `case` fixes in game units and the JSystem ones (closes most of the 474).
2. Renames and small shims (about 30 names).
3. OS gaps, GD, then DVD, AR/ARQ, GBA (the real engineering).
