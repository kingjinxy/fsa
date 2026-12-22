# Wii port: SDK dependency survey

What the game and JSystem call from the Dolphin SDK, and what libogc offers on Wii. Counts are distinct functions / call sites in `src/` and `libs/jsystem/` (grep, 2026-12-21; AR and AI counts include macro noise such as `ARRAY_SIZE` and `AIM_VELOCITY`). libogc facts come from a shallow clone of `devkitPro/libogc` and were not run on hardware. **(unverified)** marks a claim to test.

## Two problems, not one

1. **The compiler changes.** The Wii build uses devkitPPC (GCC), not MWCC. 32 files contain `__MWERKS__` blocks, 24 contain asm, and 16 use section or alignment attributes. `docs/PORTABLE.md` already describes the rule for C bodies of the asm (frsqrte, paired singles, GQR loads) from the PC port; the Wii build can reuse that work. Anything it lacks gets `#error "needs portable body"` so a missing body fails loudly.
2. **The SDK changes.** A Wii homebrew build can't use the original Dolphin SDK object code as is. libogc uses its own names (`GX_Init`, `PAD_ScanPads`, `CARD_Open`, `LWP_CreateThread`), not the Dolphin SDK names the game calls (`GXInit`, `PADRead`, `CARDOpen`, `OSCreateThread`).

## Per area

| Area | Game use | libogc | Wii differences | Plan |
|---|---|---|---|---|
| GX | 150 / 2544 | `GX_*` (`gx.h`) | GPU is Flipper-compatible | Mostly renames; wrap the few with different signatures |
| VI | 14 / 89 | `VIDEO_*` | Wii adds widescreen and 480p modes (`HW_RVL` branches in `video.c`) | Map one-to-one; take widescreen as an option later |
| OS threads, mutex, cond, queues, alarms | ~40 / ~400 | LWP (`lwp.h`, `mutex.h`, `cond.h`, `message.h`, watchdog) | Different scheduler API | Shim `OS*` over LWP; don't run two schedulers |
| OS memory (arena, heaps, `OSRound*`) | ~15 / ~40 | `SYS_*`, `sbrk` | MEM1 (24 MB) plus MEM2 (64 MB) | Decide which heaps use MEM2 |
| DVD | 17 / 65 (`DVDOpen`, `DVDReadPrio`, `DVDConvertPathToEntrynum`, `DVDReadDir`) | `DVD_*` | **A Wii can't read a GameCube disc in Wii mode.** Assets come from SD and USB (both). | Filesystem-backed shim (libfat) behind the DVD calls, trying SD then USB; the `.arc` files in `orig/files/GC4Sword_usa/` are the assets |
| CARD | 26 / 76 | `CARD_*` | `HW_RVL` branches in `card.c`; Wii has no GC memory-card slots on some models | Shim `CARD*` over files on SD or USB, in the GameCube memory-card layout so existing saves work |
| PAD | 8 / 14 | `PAD_*`, wiiuse | Wii has no GC controller ports on Wii mini and Wii U | Map to Wii Remote and Classic Controller, GC pads where present |
| AR / ARQ | ~9 / ~10 | `AR_*`, `ARQ_*` | **The Wii has no ARAM chip (unverified).** `aram.c` has no `HW_RVL` branch. | Back ARAM with MEM2; check what `AR_Init` does on Wii |
| AI, DSP | 8 + 16 / ~50 | `AUDIO_*`, `DSP_*` | Wii's DSP is compatible; JAudio uses its own ucode through `DSPAddTask` | Keep JAudio and its ucode; test early on hardware |
| GBA, SI | 8 + 1 / 34 | `si.h` (SI channels; no GBA protocol) | Original Wii keeps the GC controller ports, so GBAs link as on GameCube (`HW_RVL` branch in `si.c`). Wii mini and Wii U: no ports. | Keep the GBA code (`libs/sdk/dolphin/gba/`) over libogc SI; per-slot pluggable link backend with the DS (see `WII_PORT_PLAN.md`) |
| THP | 26 / 76 | none | Video decode is MWCC code with no portable body yet (`THP IDCT and Huffman decoders` are `#error` in `PORTABLE.md`) | Needs portable decoders for the FMVs |
| DB, EXI | 7 / 9, 0 | n/a | Debugger hooks | Stub out |
| MTX | 3 + 14 + 6 | `guMtx*` | libogc has its own matrix library | Keep the decomp's math, which is portable C |

## Recommendation

Build one thin compatibility layer that exposes the Dolphin SDK names the game uses and implements them over libogc, not a port of the SDK sources. Reasons:
- libogc already handles the Wii specifics: IOS, MEM2, interrupts, video modes, the wireless driver we need for DS.
- Mixing the decomp's SDK (OS init, interrupts, threads) with libogc's would give two owners of the same hardware.
- GX, VI and MTX are mostly renames; threads, DVD and CARD are the real work.

Exception to test: keep the decomp's GX and math (hardware-level, Flipper-compatible) if libogc's GX wrappers turn out to differ in behavior from what the game expects.

## Open questions

- **ARAM on Wii.** Does libogc's `AR_*` work on a Wii (`HW_RVL`), or does JKRAram need a MEM2-backed implementation?
- **Asset source.** Decided: SD and USB. Still open: folder layout and how the user supplies the files (their own dump, never committed).
- **Save format.** Decided: GameCube memory-card layout, stored on SD or USB.
- **Controller mapping** for a four-player game when each player's second screen is a DS.
- **Hardware coverage.** Decided: Wii and Wii U in Wii mode. Wii U has no GBA link; check its Wi-Fi behavior for DS.
- **GBA over libogc SI.** Whether libogc's SI/EXI is enough for the JOY Bus transfers, or the decomp's EXI/SI code needs porting. **(unverified)**
- **Entry point and boot.** The decomp links to the GameCube DOL layout; the Wii build is a new link with its own startup (`crt0`, `__SYS` init).

## Sizing result (`tools/wii_compat_map.py`, 2026-12-21)

The game and JSystem reference 448 Dolphin SDK functions. Not one has the same name in libogc, so every call needs a mapping.
- **221 map by a name rule** (`GXSetFoo` -> `GX_SetFoo`, `PADRead` -> `PAD_Read`, `AIInit` -> `AUDIO_Init`, `EXILock` -> `EXI_Lock`, ...). `include/wii/dolphin_compat_names.h` holds them as `#define`s. **Names only: argument types and behavior are unchecked.** Known mismatch: `OSCreateAlarm` -> `SYS_CreateAlarm` takes a different alarm type. Compile each area against libogc to find the rest.
- **227 need a hand shim or the decomp's own source.** By area: OS 84 (threads, messages, interrupts), DVD 42 and CARD (on purpose: files on SD/USB, never a plain rename), AR and ARQ (MEM2-backed), GX 17, GBA 12, GD 12, VI 7, HIO 5, PSMTX 5, DSP 4, DB 3, THP 3.
- Order of work: OS first (everything depends on it), then DVD and CARD over files, then the remaining GX, VI and PAD gaps. GD (display lists) and MTX could stay as the decomp's portable C.

## Signature check (`tools/wii_sig_check.py`, 2026-12-21)

Compared the Dolphin and libogc prototypes of the 221 renamed pairs by text, after normalising types. A text comparison, not a compiler: a hint.

| Result | Count |
|---|---|
| Identical | 93 |
| Only integer widths or type names differ (`BOOL` vs `u8`, `s32` vs `u32`, enum vs `u8`) | 89 |
| Pointer to a differently named type (check the struct layout) | 6 |
| Real mismatch | 14 |
| Not found in a header (inline or macro in one of them: `GXPosition*`, `GXColor*`, `GXTexCoord*`, `GXEnd`, `GXSetTexCoordGen`, `OSGet/SetArenaHi/Lo`, `VISetNextFrameBuffer`) | 19 |

**Real mismatches** (14):
- **Alarms (4):** `OSCreateAlarm`, `OSCancelAlarm`, `OSSetAlarm`, `OSSetPeriodicAlarm` take an `OSAlarm*` and an `OSTime`; libogc's `SYS_*Alarm` take a `syswd_t` handle, a `timespec` and a user pointer. Not a rename: write wrappers. **Remove these four from the name header.**
- **GX thread (2):** `GXGet/SetCurrentGXThread` return `OSThread*`; libogc has no separate GX thread. They go away with the GX layer (see `WII_OS_SHIM.md`, `shutdownForReset`).
- **FIFO getters (2):** `GXGetCPUFifo` and `GXGetGPFifo` return the object; libogc's versions fill one the caller passes. No game caller found.
- **SI (3):** `SIEnablePolling`, `SIDisablePolling` and `SISetXY` return a value in Dolphin and nothing in libogc (and `SISetXY` takes different argument types). No game caller found; SDK-internal only.
- **Matrix arguments (3):** `GXLoadPosMtxImm`, `GXLoadNrmMtxImm`, `GXLoadTexMtxImm` are false alarms (both take a 3x4 float matrix; my parser reads the array type differently).

**Struct layouts (checked 2026-12-21):**
- `GXRModeObj`, `DSPTaskInfo` vs `dsptask_t`, `GXFogAdjTable` vs `GXFogAdjTbl`, `GXColor`: same field order and sizes. `GXRModeObj` holds enums where libogc has `u32`; this holds because devkitPPC's enums are 4 bytes (compile-time assert, `-mrvl`), as MWCC's. Build the game with GCC's default enum size; never `-fshort-enums`.
- `GXBool` is `u8`: `GXGetGPStatus` is fine.
- `GXVtxDescList` (Dolphin, 8-byte entries of two enums) vs `GXVtxDesc` (libogc, two bytes): **different layout**, but `GXSetVtxDescv` has no caller in the game, so no wrapper yet.
- `GXPeekARGB` is **not** a plain rename: Dolphin fills a `u32` whose bytes are A, R, G, B (`tile_map_802F5040.cpp` reads them as `argb[0..3]`); libogc fills a `GXColor` with r, g, b, a. Wrapped in `src/wii/gx_shim.c`.

**Enum constants.** Of 332 `GX_`, `VI_`, `PAD_`, `CARD_`, `AI_`, `AR_`, `DSP_`, `SI_` and `EXI_` constants the game uses, 318 exist in libogc by the same name; 14 do not (`GX_COLOR_NULL`, `GX_TEXCOORD_NULL`, `GX_LIGHT_NULL`, `GX_PTIDENTITY`, `GX_TEX_DISABLE`, `GX_TF_C4`, `GX_VA_PNMTXIDX`, `GX_POS_MTX_ARRAY`, and the `GX_CMD_*` and `GX_FIFO_CMD_*` command bytes). Of the shared names, 3 differ in value: `GX_TF_CI14` (the game's header says 0x9; libogc and the hardware use 0xA for it, 0x9 is CI8), `GX_COPY_INTLC_EVEN` (1 vs 2) and `GX_COPY_INTLC_ODD` (2 vs 3). For the two copy modes the user's reading is right: they select which interlaced field a frame is copied into (`GXSetDispCopyFrame2Field` writes the mode into bits 12-13 of the copy-display register). The decomp's own `libs/sdk_gx/include/dolphin/gx/GXEnum.h` has the right values (0, 2, 3, as libogc); only `include/dolphin/gx/GXEnum.h` has them as 0, 1, 2. None of the three is used outside its header except `GXInit`'s `GX_COPY_PROGRESSIVE`, so nothing changes at runtime. I left the decomp's header alone (it is part of the matching tree); the Wii build takes the values from libogc.

## Next

1. Done 2026-12-21: the four alarm functions are wrappers (`src/wii/os_shim.c`) and `GXPeekARGB` is one (`src/wii/gx_shim.c`); both are out of the name header.
2. A list of the 32 `__MWERKS__` files with no portable body (cross-check against `docs/PORTABLE.md`).
3. The scheduler lock and heaps in the OS shim.
4. Compile real game code against the shim (not just the shim itself).
