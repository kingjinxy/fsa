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

## Next

1. A first compatibility header (`include/wii/dolphin_compat.h`) mapping the renames in the table, to size the shim.
2. A list of the 32 `__MWERKS__` files with no portable body (cross-check against `docs/PORTABLE.md`).
