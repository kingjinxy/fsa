# Wii port and DS link plan

Personal fork of the decomp (see CLAUDE.md, "Wii port and DS link"). Target build: USA `G4SE01`. Items marked **(unverified)** are assumptions to test before relying on them.

## Goals

1. Run the game natively on Wii (libogc), starting from the GameCube build.
2. Add a DS link over Wi-Fi next to the original GBA link. GBAs and DSes can be mixed in one session: each player slot is either a GBA (JOY Bus through a GameCube controller port, as on GameCube) or a DS (Wi-Fi).
3. Long term: up to 8 players.

## Design decisions

### The GBA program becomes a DS program, sent over Wi-Fi and never stored

- The GBA multiboot image (`orig/files/GC4Sword_usa/Agb/client_thread.arc`, one file, `client_thread.bin`, 33,436 bytes, ARM7TDMI) is the GBA client. On GameCube, the game JOY-boots it into each GBA.
- Its DS equivalent is a new executable for the DS (written with devkitARM, libnds and dswifi), not a conversion of the GBA image.
- The Wii shares it with the DS over Wi-Fi at session start, the way the GameCube JOY-boots the GBA. Nothing is installed on the DS: the program lives in RAM and is lost when the DS powers off.
- The DS executable is built into the Wii build as data (a build output, like any other asset, never committed).
- **(unverified)** The Wii can host a DS wireless-multiboot (Download Play style) session from homebrew, through IOS `/dev/net/wd` or a libogc path.
- A retail DS or DSi only accepts signed Download Play images, so ours needs HaxxStation or FlashMe on the DS (`DS_CLIENT_DESIGN.md`, Boot). Development uses a flashcart client (2026-12-27).
- **(unverified)** Size and RAM limits of a Download Play image. The GBA image is small, so the DS one should fit comfortably.

### Other decisions

- **SDK:** libogc for the Wii. `libs/sdk/` becomes a compatibility layer over it or is replaced by it (decide after the GameCube build runs on Wii).
- **Fork policy:** the byte-matching tree stays GameCube-exact. The port is a separate target and never matches `main.dol`. It isn't fed back upstream.
- **Code completeness:** the port needs compilable source for every function. About 35% of functions are still unmatched, so those need functional equivalents.
- **Link backend:** the game's GBA transport becomes a pluggable backend per player slot (none, original JOY Bus, DS Wi-Fi), so the game can run without a link and with a mix of GBAs and DSes.
- **GBA on Wii:** kept. The original Wii has GameCube controller ports, so GBAs connect as on GameCube. The GBA SDK code (`libs/sdk/dolphin/gba/`) has to run over libogc's SI on Wii. At most 4 GBAs at once (4 ports).
- **Wii U (Wii mode):** supported. GBAs can't connect there (no GBA link through the USB GameCube adapter), so only DS slots work. Wii mini has no ports either.
- **Assets:** read from SD card or USB drive (both supported), from the user's own extracted disc. Never committed.
- **Saves:** keep the GameCube memory-card layout so existing saves work. Written to the SD card or USB drive.
  - **Timestamp (low priority, details in `WII_SAVE_COMPAT.md`):** the save's last-used stamp is in console ticks (GameCube 40.5 MHz, Wii 60.75 MHz). The port gives the game the GameCube timebase (`os_shim`: `OSGetTime` is Wii ticks x 2/3, the clock constants are the GameCube's), so the files hold GameCube ticks with no conversion or checksum rewrite at the file boundary; Wii saves are valid GameCube saves and old ones show the right date.
  - **Real memory cards:** import a save from a GameCube card on the Wii's card slots (original Wii only), converting the stamp, and optionally write a save back to a card in the game's own card-file format. Unverified on hardware.
- **Slot assignment (for now):** a GBA takes the slot of the controller port it is plugged into (port 1 is slot 1, and so on). DSes take the open slots, lowest first, in the order they connected to the Wii. A later menu will let players choose which player goes to which slot; until then the rule above is fixed.
- **DS count:** unknown how many DSes one Wii can serve. A player limit above 4 is not planned until this is measured (see Open questions).

## Findings from GitHub sources (2026-12-21)

Read from shallow clones of `devkitPro/libogc`, `devkitPro/dswifi`, `blocksds/dswifi`, `melonDS-emu/melonDS` and `manassehpawlos-oss/NDS-Download-Play-Sniffer`.

- **libogc has a Wii wireless driver.** `libogc/wd.c` and `gc/ogc/wd.h` (added Dec 2026) open `/dev/net/wd/command` and implement init, scan and info. The header also defines the IOS ioctls a host needs: `CHANGE_BEACON`, `CHANGE_GAMEINFO`, `SET_LINKSTATE`, `MP_SEND_FRAME`, `SEND_FRAME`, `RECV_FRAME`, `RECV_NOTIFICATION`. Only scan and info have wrappers, so hosting means calling the rest through `IOS_Ioctlv` ourselves. This makes the Wii-as-host step plausible, not proven.
- **Whether a retail DS accepts Wii-hosted Download Play is not answered by these sources.** melonDS emulates the Wi-Fi hardware only. The Download Play client lives in the DS system software, which melonDS doesn't contain. The sniffer parses beacons and CRCs. `devkitPro/dswifi` has no multiboot or Download Play code; `blocksds/dswifi` provides NiFi (DS-to-DS local multiplayer with custom frames), which does not boot code on a DS.
- **Protocol write-ups exist outside GitHub.** The sniffer's README credits a Download Play protocol write-up (preserved on the Wayback Machine) and a Retrocomputing StackExchange thread. Neither has been read; both are outside GitHub, so the user would need to fetch them.
- **Fallback client delivery** if retail DS units reject Wii-hosted Download Play: a client the user installs once (the DS client in this plan, run from a flashcart or a DSi/3DS launcher), then NiFi-style frames for the link.

## Steps

1. **Wi-Fi feasibility spike.** Test (a) Wii to DS packets and (b) the Wii hosting a multiboot session that a retail DS accepts. Needs a real Wii and DS or DSi. Fallback if it fails: user-installed DS client, or a PC or phone relay.
2. **GBA protocol spec.** Disassemble `orig/agb/client_thread.bin` (capstone, Ghidra) and trace the JOY Bus traffic in `libs/sdk/dolphin/gba/` and the game's `gba_*` units. Output: message formats, timing and the UI the GBA draws.
3. **GameCube build on Wii.** Boot the existing game under libogc with no link.
4. **Link abstraction.** Pluggable transport behind the game's GBA calls.
5. **DS client.** Reimplement the GBA client's behavior on the DS.
6. **Wi-Fi transport.** Latency and loss handling for up to four DS units.

## Open questions

- Latency budget: how much delay the GBA UI tolerates compared with JOY Bus.
- How many DSes one Wii can serve at once (the limit decides what 8 players needs). The GBA limit stays 4.
- 8 players: the game is built for 4 (four Links, four player slots, four-player stage logic). Going to 8 is a game change, not a link change; plan it after the mixed link works.
- DSi and 3DS behavior in DS mode.
- Slot conflicts under the fixed rule: a GBA plugged in after a DS has taken that port's slot (the DS has to move or the GBA waits), and a DS that drops out of the middle (do later DSes shift down?). Decide with the slot menu.
- Per-slot rules when GBAs and DSes mix: who is host, what differs in the UI, how a slot swaps from one kind to the other.

## Environment

devkitPro (`wii-dev`, `nds-dev`, `gba-dev`), JDK 21, Ghidra 12.2 (`~/tools/ghidra`), capstone (`~/venvs/re`), melonDS 1.1 (`~/tools/melonds`), Dolphin, mGBA. Hello-worlds for Wii and DS compile and link; neither has been run.

## Options (low priority)

- **Interlace blur (deflicker filter) on or off.** Not the field-copy mode (`GX_COPY_INTLC_*`); the blur is the vertical filter the copy to the XFB applies, `GXSetCopyFilter(aa, sample_pattern, vf, vfilter)`. `JFWDisplay.cpp:100` always passes `vf = GX_ENABLE` with the render mode's `vfilter`. The seven taps (sum 64) weight the line above, the centre and the line below: taps 0-1, 2-4 and 5-6 (checked against Swiss's own descriptions, `emukidid/swiss-gc` `cube/swiss/source/patcher.c` and `gui/settings.c`):

  | Filter | Where | Blend (above / centre / below) |
  |---|---|---|
  | `{8, 8, 10, 12, 10, 8, 8}` | the game's interlaced 640x448 mode (`lbl_8049F090`, `pane_ctrl_804023D0.cpp`, `tu_8013AAD4.cpp`) | 25 % / 50 % / 25 % (deflicker) |
  | `{4, 8, 12, 16, 12, 8, 4}` | Swiss's lighter option | 18.75 % / 62.5 % / 18.75 % |
  | `{0, 0, 21, 22, 21, 0, 0}` | the game's progressive mode; the SDK's own "off" | 0 / 100 / 0: no blend with neighbouring lines (the three centre taps only resolve the 3 MSAA samples of the same pixel) |

  **Against Swiss's "Force Vertical Filter":** for 480p ("other video modes") Swiss's default (Auto = 0) is `{0, 0, 21, 22, 21, 0, 0}`, the same as this game's progressive mode, so **the game is already unblurred in 480p**. Swiss's patch matters when it forces a game that renders 480i into 480p: the interlaced filter would then stay on a progressive picture. That is the case to cover here too if a "force 480p" option is added later: pass the centre-only filter whatever mode object the game picked. The setting: a user choice stored beside the saves, **Original** (default, as the game) / **Light** / **Off**, which replaces the mode's `vfilter` at that one call (and `GXInit`'s). Swiss has a sixth variant for 240p/288p that is not relevant here. Check which looks right on the Wii's own 480i output.

## Widescreen (2026-12-22)

Decided (user): widescreen is an option; 4:3 stays available and is what comparisons with the original use. A later step
changes game logic to use the 16:9 view too (players, camera zoom, on-screen checks), so in widescreen it will no longer
play exactly like the original; 4:3 must stay unchanged.

- Output is anamorphic: the same 608x448 frame, stretched by the TV.
- First step, tried in a test build (not in the port): drawing only, in `Camera_804AA9E4::loadGXState_8030DFE8`, pass
  `GXSetProjection` a copy of `mLoadedProjMtx_0xa4` with `m[0][0] *= 0.75` and `m[0][3]` shifting the view centre so it
  stays within `mVisibleBox_0x154` (centred if the box is narrower than the wide view). Without the shift, level edges
  show backdrop. Game matrices are untouched.
- The tested code, replacing the `GXSetProjection` call (`<string.h>` is already included):

  ```cpp
  Mtx44 wide;
  memcpy(wide, mLoadedProjMtx_0xa4, sizeof wide);
  f32 half = (4.0f / 3.0f) / wide[0][0];           // half-width of the 16:9 view
  f32 cx = -mLoadedViewMtx_0x74[0][3];             // view centre
  f32 lo = mVisibleBox_0x154.i.x, hi = mVisibleBox_0x154.f.x;
  f32 to = hi - lo < 2.0f * half ? 0.5f * (lo + hi)
           : cx < lo + half ? lo + half : cx > hi - half ? hi - half : cx;
  wide[0][0] *= 0.75f;
  wide[0][3] = -(to - cx) * wide[0][0];
  GXSetProjection(wide, GX_ORTHOGRAPHIC);
  ```

- Left: the Wii's 16:9 setting switches it (`CONF_GetAspectRatio`); HUD, menus, movies, fades; light/reflection
  matrices; culling; rooms narrower than the view.

**GameCube version:** the camera fix could also be a Gecko code for the original game (USA `G4SE01`): replace
`bl GXSetProjection` at `0x8030E084` (in `loadGXState_8030DFE8`) with code that changes `m[0][0]` and `m[0][3]` of the
matrix in r3 as above, calls it and restores both. HUD and menus would still stretch; the display must be set to 16:9
by hand. Not written or tested.

## Testing on hardware (2026-12-22)

NTSC Wii, SD card. `tools/wii_package.sh <objdir>` lays the card out in `build/wii/card`. A crash shows libogc's
screen (registers and call stack; photograph it), also after `OSPanic`. R + Z + B + D-pad down on a GameCube controller
returns to the Homebrew Channel at once (not through the game's reset, which only goes to the title screen),
waiting only for a save being written.

- **Network debugging (high priority, 2026-12-22):** push builds with `wiiload` (port 4299, Homebrew Channel), stream
  the log to the computer over Wi-Fi, then crash reports. libogc's TCP GDB stub only drives the GameCube broadband
  adapter. The Wii is at a LAN address the user gives.

## To do next (2026-12-22, end of day)

- **Quit, then start again at once: crashes** (fixed, user 2027-01-01; what follows is the old note). The card log holds only the run that quit, so the failed start
  dies before the port opens the card; the cleanup before quitting did not fix it. Next: the user installs the Homebrew
  Channel in Dolphin to reproduce it; get the crash screen's addresses if one shows.
- **Delay the Nintendo logo until after the video mode change**, so that it fades in smoothly (user).
- Power button's direct power off: not yet tried on the Wii.
- GBA connectivity, DS connectivity, widescreen.
- **GBA link logging is in the port** (2026-12-23): once a second, `gba port N:` (transfers, bytes, average and longest
  time) and `gba sprites player N:` (frames where all wanted sprites fit a record). Dolphin, one GBA, menus and prologue:
  54 transfers a frame at about 260 us, so the link is busy about 14 of 16.7 ms. Needed: a run in houses on the Wii.
  With 2 / 3 / 4 GBAs: 27 / 19 / 15 transfers per port per frame, about 14 / 15 / 16 ms in all (84-94 % busy). The
  first four-GBA run stalled after "audio data load end" with no frames; the rerun did not. Cause unknown.
  Later: a back-to-back transfer test for the hardware maximum; compression needs a patched GBA program.
- **Wii side of Download Play** (serving the DS client): still to be written; after the DS Wi-Fi testing (user,
  2026-12-23).
- **GBA link traffic: test on the Wii** (2026-12-23): log transfers (count, size, time per port) to see how often records
  go out and what they cost, and whether the serial link explains the half-rate GBA view (guess: one transfer at a time
  across the four ports). Dolphin's model gives about 13 kB/s per transfer stream; not measured on hardware.

## Lockstep comparison with the original (idea, 2026-12-23)

Run the port and the original GameCube game on the same controller inputs and stop at the first difference in state.

- Count game logic frames, not video frames; match up again at scene changes, the faster side waits (loading times differ).
- Original in Dolphin: a breakpoint at the pad read writes the port's inputs in; compare the random seed, player
  positions and similar values (same symbols in both). The port doesn't wait; it sends inputs and state.
- First both builds in Dolphin on the PC, then the real Wii over the network.
- Risks: seeds from the clock, game logic that depends on load timing, float rounding (different compiler), Dolphin's
  debugger speed, and both sides need the same save file and settings.
- Scope: GameCube controllers only. **Later: the GBA link** too (what the console sends each GBA and the key words
  that come back).

**Built (2026-12-23), recorded-log form:** put a file `fsa/record` on the card (`LOCKSTEP=1 tools/wii_package.sh`),
play from power-on with **no save** and controller 1 only, then `python3 tools/lockstep.py log.txt`. The port logs its
inputs, the seed, an actor hash and the players; the script drives the original in stock Dolphin through its GDB stub
(about 10 frames a second), matching by scene and frames since it began. Seeds: fixed at stage start in both, and copied
from the port at each scene change (load lengths differ). Live over Wi-Fi: `python3 tools/lockstep.py --wii <ip>`, started before the game
(not together with `wii_log.py`, which takes over the connection); the original follows behind and the stream is kept in
`wii_run.log`. Not done: saves, GBA.

**Built (2026-12-23), checking on the console itself:** no PC link and no Dolphin. The port writes its run into a
patched copy of the disc image, and the original, started from that image, plays it back and compares.

1. Once, on the PC: `python3 tools/lockstep_disc.py patch game.iso patched.iso` (USA `G4SE01`; game data, never in git).
2. Put it on the card as `games/G4SE01/game.iso`: front SD slot for Nintendont, SD Gecko for Swiss. The port looks
   there (front slot, then Gecko A, B). Swiss needs the file unfragmented.
3. Play the port with `fsa/record`, from power-on, **no save**, controller 1 only. Quit normally (up to a second is
   lost otherwise). The image says `lockstep: recording into ...` in the log.
4. Start the image (empty memory card). It stops with the differing values on screen, or `NO DIFFERENCES` when the
   recording runs out. `lockstep_disc.py put patched.iso` empties it so it plays normally; `put patched.iso log.txt`
   loads a text log instead.

The hook (`tools/lockstep_hook.c`) sits at the start of the heap, which moves up 14 KB. Tested in Dolphin only:
not on a console, not under Nintendont or Swiss.

## To do: enhancements

- **On-screen GBA view at 60 FPS: done as an option** (2026-12-23): card file `fsa/smooth`; players without a GBA only,
  when the sprites fit one record (19). Measured in the Lake Hylia house (Dolphin): the old man lagged the scroll on 3 of
  5 scroll frames without it, on none with it. Untried: the boomerang, crowded scenes, the Wii. Real GBAs: unchanged.
- **Full-rate GBA view** (user, 2026-12-22): some elements of the on-TV GBA screen (inside houses and caves) and of the
  real GBA program appear to render/update at half or a third of the frame rate. Raise them to full rate if possible;
  DS only is acceptable if the GBA can't. Cause not yet investigated; measure the original first (frame and link timing
  rule). This is a change from the original's behaviour, made on purpose.

  **Cause, read from the code (USA `G4SE01`; not yet measured on screen):** world sprites are sent every other frame.
  `showGbaSprite_803075AC` puts them in a 40-entry list; `fn_803064A8` sends an entry once and `fn_80304D64` then
  holds it at timer 0 for one frame before freeing it, so the actor's next call is skipped and the one after sends again.
  Records alternate between two 19-sprite tables (`fn_803068D0`, and the GBA program the same way), and the screen shows
  both. A record holds 19 sprites with one GBA, 17 / 9 / 5 with two to four; sprites that don't fit wait, so update less
  often still. The 16-entry list (small ids) is sent every frame. Some header fields also alternate (layer mask halves,
  counters). For 60 FPS: the TV's GBA window and the DS can be given every sprite every frame; a real GBA would need its
  program changed, or the stale table's sprites show as doubles.

## Disc files (2026-12-22)

The user extracts their own disc (`dolphin-tool extract`) and copies `sys/` and `files/` into `fsa/` on SD or USB
(`fsa/sys/fst.bin`, `fsa/sys/boot.bin`, `fsa/files/...`), next to `fsa/saves/`. SD is tried first.

- The DVD calls are our own (`src/wii/dvd_shim.c`, built; `tests/wii_dvd`). File numbers, directory order and name
  matching come from the disc's `fst.bin`.
- One reader thread, by priority then age. A missing file or failed read is the drive's fatal error, so the game shows
  its disc-error screen (whose text says "disc").
- Differences from the drive: no seek time; a busy read is cancelled only after it finishes; callbacks run on the reader
  thread with interrupts off instead of in an interrupt.
- Timing (decided 2026-12-22): assume that disc read timing and memory copy timing (ARAM stand-in in MEM2) don't
  measurably affect the game. Read and copy at full speed, add no artificial delays, and fix problems only if they show
  up. Frame and link timing are not covered by this and are still to be preserved.
- Left: mounting SD/USB at boot (`fatInitDefault` and USB init, in the port's startup code), testing on hardware.

## Audio memory (2026-12-22)

ARAM is a 16 MiB block of MEM2 (`src/wii/ar_shim.c`, `tests/wii_aram`); what was in MEM1 stays in MEM1.

- "ARAM addresses" are the block's physical addresses (0x10xxxxxx). Dolphin's source (`HW/DSP.cpp`, `ReadARAM`) has the
  Wii DSP's sample reads go to physical memory, MEM2 when bit 28 is set, so the sound code needs no translation.
- Copies run when posted, on the posting thread; callbacks with interrupts off. Destinations are flushed to memory,
  because the game invalidates them afterwards as it would after a DMA.
- GameCube vs Wii DSP, checked against Dolphin's source (2026-12-22): one DSP core model for both; the game's program
  (`jdsp` in `dsptask.c`, 7456 bytes) hashes to 0x2FCDF1EC, which Dolphin lists as Four Swords Adventures' Zelda-family
  program. Differences: no ARAM (sample reads go to main memory), and the output rate is 48000/32000 Hz instead of
  48043/32029 (0.09% lower). Dolphin also shows Nintendo's Wii builds of this program family (TP Wii, Galaxy) do not use
  ARAM: they take a base address (command 0x0E) and DMA samples from main RAM. Why they changed is not in Dolphin. Lower
  concern than it first looked: Dolphin's model of Nintendo's own Wii library (AXWii, `AXVoice.h`) reads samples through
  the same accelerator from main memory, so that hardware path is in normal use. The DMA method stays the fallback.
- Dolphin's low-level DSP code (`DSP/DSPAccelerator.cpp`, `HW/DSP.cpp`, `HW/DSPLLE`): address registers keep 30 bits,
  enough for MEM2 physical addresses even as ADPCM nibble addresses (0x20xxxxxx). The DSP runs at CPU clock / 6: 81 MHz
  on GameCube, 121.5 MHz on Wii. **Risk:** accelerator *writes* on Wii go to MEM2 at the "ARAM" offset (marked
  unverified in Dolphin), and the family's program writes zeros to ARAM at start-up; low offsets would overwrite the
  start of MEM2. Find the addresses with an LLE run (guard or reserve that area).
- Block length is the program's choice, not the hardware's: the game mixes 80-sample subframes (2.5 ms at 32 kHz), 7 per
  output buffer (17.5 ms). The 5 ms / 3 ms figures belong to Nintendo's AX library, which the game does not use.
- Not checked: the sample path on a real Wii or with the game's DSP microcode, and whether that microcode (made for the
  GameCube's DSP) runs on the Wii's. That is the first thing to test once audio tasks exist.

## Output sample rate: 32,028.5 Hz (GameCube) vs 32,000 Hz (Wii), 2026-12-22

Searched the source and `main.dol`'s float constants and integer immediates (USA). The first two changes are made:

| Where | Depends on | For the Wii |
|---|---|---|
| `JASAiCtrl.cpp` `sDacRate` (initial value and `setOutputRate`) | true output rate: pitch of effects, instruments, streams; sequence tempo | exactly 32000 |
| Movie audio (`thp_read_thread`, `MixAudio`) | copied sample for sample; the files carry 534.34 samples per 59.94 Hz frame, i.e. authored for 32028.5 although the header says 32000 | resample 32028.5 -> 32000 |
| `JASChannel.cpp:350`, `JASAiCtrl.cpp:161` (`32028.5f / dacRate`) | reference speed of envelopes and LFOs | keep |
| `JASBank.cpp:82` `16736.016f` | a built-in waveform's rate, divided by `dacRate` | keep |
| 48000 branches | 48 kHz output mode, which the game does not select | keep |
| `THPPlayerSetVolume`: 32 samples per ms | volume ramp length | keep (exact on Wii) |
| `JASTrack::seqTimeToDspTime`, other counts of audio subframes/frames | 2.5 ms per subframe instead of 2.4978 | keep (0.09% longer) |

Without the movie resample: the player holds video back when it gets more than one frame ahead of the audio, so they stay
in sync, but a frame repeats about every 19 s and movie audio is 0.09% low. Nothing has been run; no game code links yet.

## Audio tasks (2026-12-22): the game's DSP program runs in Dolphin LLE

The SDK's `dsp.c`, `dsp_task.c` and `dsp_debug.c` are built, with the game's `osdsp*.c` overriding the handler as in the
original, and two interrupt hooks in `os_shim.c`. libogc's DSP layer is not used. `libs/jsystem/*.c` are compiled as C++,
as the original build does. `tests/wii_dsp` (low-level emulation): the program boots, and one voice plays a sine from the
ARAM block in MEM2, PCM16 (rms error 5 of 7976 peak) and ADPCM (56 of 8196), silent on the unconnected channel. Its
start-up writes change `0x90000000-0x9000001F`; libogc's MEM2 arena starts at `0x90000800`.
Not covered: real hardware; looping, pitch other than 1.0, filters, effects lines, many voices; the AI output path.

Also made: `sDacRate` = 32000 on Wii; movie audio resampled 32028.5 -> 32000 (`include/wii/resample.h`,
`tests/wii_resample`; 16 taps, error -84 dB at 440 Hz, -41 dB at 12 kHz). The movie player has not run.
