# GBA link protocol (draft spec)

How the game talks to each GBA, taken from the decomp (`libs/sdk/dolphin/gba/`, `src/game/tu_803006E8.cpp`, `src/game/tu_803099FC.cpp`, `src/game/tu_80301CD0.cpp`) and a first look at the GBA program (`orig/agb/`, extracted from `Agb/client_thread.arc`). USA `G4SE01`. **Confirmed** = read in source; **inferred** = my reading, to check; **todo** = not yet analyzed. The DS client and the Wi-Fi transport have to reproduce the logical layers (2-4), not the JOY Bus bytes (layer 1).

## Layers

1. **JOY Bus (SI)**: byte commands to the GBA. GBA-specific, replaced on DS.
2. **Boot and handshake**: JOY boot of the program, game-code check, first packet exchange.
3. **Per-frame transfer**: host sends a record of 12-26 words, the GBA returns one key word.
4. **Packet sync**: a 0x20-byte packet per port, echoed with a tick.

## 1. JOY Bus commands (confirmed)

One SI transfer per command, 60 us minimum gap between them (`gba->delay`). The device type reported by SI must be `0x00040000`.

| Command | Out bytes | In bytes | Meaning |
|---|---|---|---|
| `0x00` | 1 | 3 | status. Valid if in[0]=0, in[1]=4; in[2]=status |
| `0xFF` | 1 | 3 | reset the GBA's JOY unit (same reply) |
| `0x14` | 1 | 5 | read one 32-bit word; in[0..3]=data, in[4]=status |
| `0x15` | 5 | 1 | write one 32-bit word; in[0]=status |

Status byte, masked with `0x3A`: `0x02` = a word the host wrote hasn't been read by the GBA yet; `0x08` = the GBA has a word for the host; `0x10` and `0x20` = two flags the GBA program sets itself (they appear as `0x30` in nearly every healthy exchange). Word order is as in the transfer; byte order of words on the wire is as the host sees them (big-endian words in host memory).

## 2. Boot and handshake

Messages for one port's client thread (confirmed from `fn_80300E1C`): 1 exit, 2 reset, 3 reset and wait, 4 send ack word, 5 send packet, 6 probe, 7 boot, 8 reset and handshake, 10 transfer. Timeouts 500 ms (3, 5, 10) or 1 s; retry sleep 15 ms.

- **Probe (6):** SI type `0x80` = busy, retry; `0x40000` = GBA present; `0x8` / `0x40` = other devices, give up.
- **Boot (7):** the standard Nintendo JOY boot (`GBAJoyBoot`, key exchange with DSP ucode `GBAKey`), sending `client_thread.bin` (33,436 bytes). Before sending, the host patches the program header: bytes `0xAC..0xAF` = the disc's game code (`g4se` on USA), byte `0xBD` = header checksum (`0xE7` minus the sum of `0xA0..0xBC`), word at `0xC8` = `OSGetTick()` at start. If the GBA is already booted (JoyBoot returns state 3 with no flag combination `0xA`), skip to the handshake.
- **Handshake (8, and after 7):**
  1. status must be `0x28`; read one word = the GBA's game code. It must equal the disc ID's first 4 bytes, or `g4se` (US) / `g4sj` (other), chosen by `fn_801365A8() == 0`.
  2. status `0x20`; write the disc ID's first 4 bytes; status must then be `0x30`.
  3. write `0x04000000` (command 4); status must have `0x30`.
  4. eight times: status must be exactly `0x38`; read one word. The eight words fill the client's 0x20-byte packet.
  5. callback = packet sync (4).

**DS equivalent (inferred):** delivery of the program replaces 7; steps 1-4 become a one-shot hello (identity, game code, first packet) in a message.

## 3. Per-frame transfer (message 10, confirmed)

Each frame, per GBA:

1. Host writes N words from the client's transfer buffer (a copy of the player's record, `lbl_80506DE8[player]`). N is `{0x1A, 0x18, 0x10, 0x0C}[mTransfer[3] & 3]` (`lbl_80541618`). Before every word except the first of a size-0 record, status must be `0x30` (or `0x32`, meaning the previous word not yet taken).
2. Host reads one word of key state (status `0x30` required, bit `0x02` clear).
3. The key word is valid only if its low byte equals an 8-bit CRC (polynomial `0xCD`, seed 0; `fn_803006E8`) over the 16-bit value `((word >> 16) & 0xFF) | (word & 0xFF00)`.

Each GBA frame is therefore one record out and one key word in. Round trip budget on JOY Bus is one record per frame.

### Key word (confirmed from `pollInputs_8030A43C`)

| Bits | Meaning |
|---|---|
| 0-7 | CRC-8 (above) |
| 8 | GBA R button |
| 9 | GBA L button |
| 15 | a status flag the GBA sets from a bit of its own state (meaning **todo**; host stores it per slot) |
| 16 | A |
| 17 | B |
| 18 | Select |
| 19 | Start |
| 20 | Right |
| 21 | Left |
| 22 | Up |
| 23 | Down |

Bits 16-23 and 8-9 follow the GBA's `KEYINPUT` register order. The game converts them to its own pad bits (`JUTGamePad`-style: Left `0x1`, Right `0x2`, Down `0x4`, Up `0x8`, R `0x20`, L `0x40`, A `0x100`, B `0x200`, Select to `0x400`, Start `0x1000`). The names of the game-side bits are **inferred** from standard JUT values; check against `JUTGamePad.h`. A DS has two more buttons (X, Y) and a touch screen the GBA lacks.

### Record sent to the GBA (partly confirmed)

A 0x68-byte union (`cls_804AA858Sub11C`): header (kind in the high nibble of byte 3: 5 or 14 for records the game keeps), player index, mode (selects the layout of bytes 4-7), a checksum over bytes 8-end, then either 24 message words or four player marks plus 20 sprite words. Sprite words are GBA OAM-like (10-bit id, y, 9-bit x, kind). **So the GBA draws what the host tells it, as sprites.** The tile graphics are not in the GBA program: the host uploads them after the handshake (see below). Full field list: **todo**.

## 4. Packet sync (message 5 and `fn_80300A8C`, confirmed in outline)

One 0x20-byte packet per port (`GbaPacket_80300A8C`): byte 0 flag, byte 1 port, bytes 2-3 state, word at 4 = tick at start, word at 8 = tick echo, word at 0xC = shared value. The host sends command word `0x02000000` then the packet's eight words (message 5) when it changed, command `0x03000000` as acknowledgement (message 4), and reads the GBA's 0x20 bytes back. After each exchange both sides exchange a tick word: the host writes `OSGetTick()` and the GBA must echo it unchanged. This detects a GBA that stopped responding or lost sync. The full meaning of the packet fields is **todo**.

## Record kinds and asset upload (confirmed from `tu_80301CD0.cpp`)

The first word of a record carries the kind in its high nibble. Payload words per record = size-table entry minus 2 (the 2 header words carry the kind, player, mode and checksum). The host picks the kind each frame:

| Kind | Sent when | Content |
|---|---|---|
| 5 | normal play, the player's character is in the game (`mPlayerMask` bit set) | scroll, the other players' marks, the mode's status bits, up to 20 sprite words, the layer's mask word |
| 14 | same record as 5, sent when the player's bit is **not** set in `mPlayerMask` (the GBA player has no character on screen) | the same fields as 5 |
| 9, 13 | idle / nothing to show (`fn_8030801C`): 9 in game mode 7 or game state 11/12, otherwise 13 | four player marks, hidden sprites |
| 6 | start of a file upload | word 0 = flag (compressed or not), word 1 = destination address on the GBA |
| 7 | file data | the next N-2 words of the file |
| 8 | last file data record | the rest; then the host waits 60 frames for an ack |
| 10 | start of a message (text window) | message words (byte-swapped halfword pairs) |
| 11 | message continues | next message words |
| 12 | last message record | the rest |

**Acks:** the host leaves an upload or message waiting until the GBA's key word has `2` (file received) or `3` (message shown) in its top byte (`client->mKeys >> 24`). While waiting it sends idle records. Each record also carries an 8-bit checksum over bytes 8 to the end.

**The graphics and sound are uploaded by the host, not stored in the GBA program.** After the handshake the host queues files (names, destination addresses, `fn_80304xxx`/`queueGbaFile_80304C10`) and sends them as kind 6/7/8 records, one file at a time, 32 files per player at most:

| File (from the disc's resource archive) | GBA destination |
|---|---|
| `end_code_scl.bin` (markers `0xAAAAAAAA` first, `0xFFFFFFFF` last: start and end of the batch) | none (marker) |
| `sound_data.szs` | `0x02033000` (EWRAM) |
| `gb_ch_obj_base_sch.szs` | `0x06010000` (VRAM, sprite tiles) |
| `gb_cl_obj_base_scl.szs` | `0x05000201` (palette RAM) |
| `player_sch.szs` | `0x02034000` |
| `bg_a_spl.szs` | `0x0203C000` |
| `player_sob.szs`, `enemy_both_sob.szs`, `enemy_both2_sob.szs` | `0x02010000`, `0x02021000`, `0x02018E00` (sprite objects) |
| `moji_english_sch.szs` / `moji_japan_test_sch.szs` (by language) | `0x02038000` (font tiles) |
| per-stage background tiles and palette (names from the stage) | `0x06000000`, `0x05000001`, `0x06017000` |
| message-window and other per-screen files | `0x0600C000`, `0x0600E000` |

`.szs` files are Yaz0-compressed; the GBA decompresses them to the destination (flag word of kind 6; the decompressor is in the GBA program, **todo: locate it**). The file contents are GBA-format tiles and 15-bit palettes. **A DS can use the same data**: its 2D engine is a superset of the GBA's, so tile, palette and sprite formats carry over. What changes is where VRAM banks map on the DS.

**Where the files are (confirmed):** `orig/files/GC4Sword_usa/data.arc` (Yaz0-compressed RARC, 399 entries). 146 of them are GBA assets: `*_sch.szs` (tile data), `*_scl.szs` (palettes), `*_sob.szs` (sprite objects), `*_spl.szs`, `sound_data.szs`. Each `.szs` is plain **Yaz0** (the same compression the GameCube uses), and the `.bin` twins are the uncompressed data (for example `player_sob.bin` is 35,284 bytes, the raw size of `player_sob.szs`). Per-stage files come in sets: `bg_<letter>_sch.szs` (about 12-16 KB), `bg_<letter>_scl.szs` and `bg_<letter>_gb_scl.szs` (about 350-380 bytes), plus `_ura_` palettes (200 bytes). I extracted them to `orig/agb/assets/` (git-ignored) with a small Yaz0 + RARC reader.

**Upload size per GBA (stage A, English), from the real files:** 92,772 bytes compressed, 178,856 bytes raw (11 files). That is the whole startup batch in the table above except the per-screen message files.

| File | Compressed | Raw |
|---|---|---|
| `sound_data.szs` | 1,429 | 1,924 |
| `gb_ch_obj_base_sch.szs` | 16,111 | 28,672 |
| `gb_cl_obj_base_scl.szs` | 355 | 512 |
| `player_sch.szs` | 7,901 | 16,384 |
| `bg_a_spl.szs` | 6,922 | 8,192 |
| `player_sob.szs` | 17,599 | 35,284 |
| `enemy_both_sob.szs` | 8,063 | 15,586 |
| `enemy_both2_sob.szs` | 17,250 | 30,830 |
| `moji_english_sch.szs` | 3,830 | 16,384 |
| `bg_a_sch.szs` | 12,973 | 24,576 |
| `bg_a_gb_scl.szs` | 339 | 512 |

On JOY Bus the payload is (record size - 2) words per frame, 24 words at the largest size, about 5.8 KB/s at 60 fps, so the original startup upload takes roughly 16 seconds per GBA (**estimate**, assuming one record per frame). A Wi-Fi link moves 93 KB in well under a second, so the DS link can send the files in one burst.

The sound file is only 1.9 KB raw, so the GBA does not receive audio samples: it is a small table for the GBA program's own sound engine (**todo: confirm**).

## Asset formats (decoded from the extracted files)

All after Yaz0 decompression. Checked on the files listed, not on all 146.

- **Palettes (`*_scl`)**: 512 bytes = 256 little-endian BGR555 colors, bit 15 clear in every color checked (`gb_cl_obj_base`, `bg_a_gb`, `player`). This is the GBA and DS palette format as is. The two palette destinations are the BG palette (`0x05000000` area) and the OBJ palette (`0x05000200` area); the host's addresses end in `...01` (`0x05000001`, `0x05000201`), meaning of that low bit **todo**.
- **Tiles (`*_sch`)**: whole numbers of 32-byte tiles (4 bits per pixel; `gb_ch_obj_base` 896 tiles, `player` 512, `bg_a` 768, `moji_english` 512). 4bpp is confirmed by the sprite files below, whose attributes use palette banks, never the 256-color flag.
- **Sprite objects (`*_sob`)**: a table of GBA OAM cels.
  - `u16` count N, then N+1 `u16` byte offsets (the last equals the file size), then the cels.
  - A cel is any number of 6-byte entries: OAM `attr0`, `attr1`, `attr2` (little-endian), with the coordinates relative to the sprite's origin (y in 8 bits, x in 9 bits, both wrapping).
  - Checked on `player_sob` (981 cels, 5,553 entries), `enemy_both_sob` (342, 2,483), `enemy_both2_sob` (974, 4,813) and `enemy_gc_sob` (1,348, 8,476, not uploaded to the GBA): every cel size is a multiple of 6, no entry uses the 256-color flag or rotation/scaling, and tile indices stay below 1,024, the size of the GBA's 32 KB sprite tile area at `0x06010000`.
- **Other files**: `bg_a_spl.szs` (8,192 bytes), `*_ura_scl.szs` (200 bytes) and the `.bin` BG animation files (32,768 bytes) are **todo**.

**For the DS:** the DS 2D engines take the same 15-bit palettes, 4bpp tiles and OAM attribute words, so the data needs no conversion. What the DS client has to do is set up VRAM banks so the destination addresses land where the DS expects them: the DS main engine's BG VRAM is at `0x06000000` like the GBA's, but sprite tiles are at `0x06400000`, not `0x06010000`; DS OBJ attributes also have a different 1D/2D tile-mapping setup (the GBA program's `DISPCNT` value is **todo**). The DS has two screens, so the extra screen can show what the GBA could not (for example the map).

## Display and sound setup of the GBA program (read from the decompile, first pass)

- **Video mode:** `DISPCNT` is first set to `0x1200`: mode 0 (four text backgrounds, no bitmap or affine background), BG1 and sprites enabled, sprite tile mapping **2D** (bit 6 clear). Later code may change the enable bits; the init is in `FUN_020265a4`.
- **Registers the program refers to** (from the literal pools of the unpacked image): `DISPSTAT`, `BG0CNT` to `BG3CNT`, the four horizontal and vertical scroll pairs, `WIN0H` and `WININ` (windows), `BLDALPHA` and `BLDY` (blending), the sound registers `0x60-0x88`, DMA0 and DMA3, interrupt registers (`IE`, `IF`, `IME`, `WAITCNT`), `KEYINPUT`, and the JOY registers. There is no timer and no affine background register.
- **Sound:** only the GBA's PSG channels (two square waves, the wave channel, noise) plus the master registers. No direct-sound FIFO, so no PCM samples, and `sound_data.szs` (1,924 bytes raw) is therefore a table of notes or instruments for the PSG, not audio. **The GBA's own sound hardware is not reachable from DS mode, for homebrew too.** The DS ARM7 sees the DS's 16-channel sound unit, not the GBA's registers at `0x04000060-0x04000088`. GBA mode is a separate hardware mode: `swiSwitchToGBAMode()` (libnds, ARM7 only) writes `0x40` to the halt register and the console restarts as a GBA running the cartridge in slot 2, and it can't run code from RAM or run DS code at the same time. DSi and 3DS have no slot 2. So the DS client plays the sound itself on the DS unit: DS channels 8-13 have a PSG square mode (7 duty ratios; the GBA's 4 duty ratios are a subset, envelope and sweep are done in software), channels 14-15 have noise, and the GBA wave channel's 32 four-bit samples can play as a looped PCM8 channel (all **inferred** from the libnds headers' `SOUND_FORMAT_PSG` and `SOUND_FORMAT_8BIT`, not tested). Layout of `sound_data` in the section below.
- **VRAM use** (from the host's destinations): the BG tiles at `0x06000000` (up to `bg_*_sch`, about 24 KB), screen data in the area around `0x0600C000` to `0x0601xxxx`, sprite tiles at `0x06010000`, the OBJ palette at `0x05000200`, BG palette at `0x05000000`. The program builds the BG screen data itself from records (the host sends no tilemap files); details **todo**.

**Mapping to the DS main engine:** mode 0, BG tile and screen bases at the same offsets inside the BG VRAM window (`0x06000000`), sprite tiles at `0x06400000` with 2D mapping (clear `DISPCNT` bit 4 on the DS), palettes at `0x05000000` and `0x05000200` (the same). Windows and alpha blending exist on the DS in the same registers. These are straightforward: the work is in the sound and in the screens' tilemap code, which has to be reimplemented because it comes from the GBA program, not from a file.

## `sound_data.szs` layout (first look at the 1,924 raw bytes; **inferred**, not yet confirmed against the driver)

| Offset | Content |
|---|---|
| `0x000` | small header (`04 00 00 00`, `00 00 00 00`, `04 00 00 00`) then a `u16` offset table, 17 entries (`0x0020`, `0x0036`, `0x0051`, ... `0x01C2`) |
| `0x020`-`0x1DF` | 17 short scripts, one per sound effect: byte streams of note and command bytes (`0xC0`-`0xC6` look like durations, `0xE0`-`0xE9` like settings, `0xFF` ends a script) |
| `0x1EC`-`0x284` | tables of `u16` offsets into the scripts (per-channel lists: groups of 4-8 entries) |
| `0x288`-`0x2EF` | instrument or envelope records (12-16 bytes each, with values like `0x7FFF`, `0x4268`, `0x2EE0`, `0x2710`) |
| `0x2F0`-`0x30F` | **two GBA wave-RAM patterns**, 16 bytes each (32 four-bit samples, high nibble first): a sine-like wave (`04 79 bc de fe dc b9 74`, repeated) and a second shape (`79 ad ed a9 75 41 01 45`) |
| `0x310`-`0x3CF` | table of 8-byte entries (`02 00 02 00 b2 00 00 30` and similar): likely note or frequency settings, field meanings unknown |
| `0x3D8`-`0x77F` | music: a header (`04 00 00 00`, `04 00 00 00`), then `u16` offsets (`0x0006`, `0x000E`, `0x0029`, `0x0094`, `0x00F9`, `0x0164`, `0x01DC`) to seven tracks of note and command bytes (`0xF0`/`0xF4` look like jump or loop, `0xC0`-`0xC8` durations) |

The structure fits a small custom sequencer driving the four PSG channels. Decoding the commands exactly needs the driver in the GBA program (the code that writes registers `0x60-0x88`); that is the next step for the sound work. The wave patterns are directly reusable as PCM8 loops on the DS. The 17 effect scripts and 7 music tracks bound the size of the job: this is a small data set, not a large sample library.

## The GBA sound driver (located in the decompile; **inferred** from a first read)

It is a complete software sequencer, not a thin register wrapper. Functions in the unpacked image (base `0x02025800`):

| Function | Size | Role (inferred) |
|---|---|---|
| `FUN_0202d1dc` | 88 | init: sets master sound registers, clears state, calls the table and voice setup |
| `FUN_0202d250` | 18 | per-frame tick: runs `FUN_0202ed7c`, `FUN_0202e550`, then `FUN_0202d72c` |
| `FUN_0202d72c` | 582 | per-frame voice update; writes the PSG registers for all four channels |
| `FUN_0202d280` | 206 | instrument lookup: picks an entry by note; entry types `0x00` (direct), `0x10` (key-split table), `0x11` and `0x12` (note-indexed or range tables) |
| `FUN_0202d9c0` | 454 | note on: finds an instrument, allocates a voice (`FUN_0202de2c`), sets its envelope, length and pitch |
| `FUN_0202db8c`, `FUN_0202dc60`, `FUN_0202dccc` | 178, 86, 278 | the actual register writes for square 1, square 2, wave and noise |
| `FUN_0202dfc8` | 344 | likely the script command interpreter (to confirm) |

So the driver reads the `sound_data` scripts, allocates one of four voices per note, applies instrument and envelope data, and writes the GBA PSG registers.

**Two ways to get the same sound on the DS:**
1. **Reimplement the driver in C for the DS ARM7** from the decompile, replacing only the register writes (`FUN_0202db8c`, `FUN_0202dc60`, `FUN_0202dccc`) with DS channel setup. Keeps behavior exact. Size: about 4 KB of Thumb code to read in full, most of it already decompiled.
2. **Write a new sequencer** that plays the same data with a DS-native engine (for example maxmod's synth). Less work to start, but it will not match the original sound.

The GBA program is ARM code, and the DS's ARM7 is the same CPU, so the driver's own code could in principle run on the DS with only the register writes patched. **That would mean shipping bytes from the original program inside the DS client.** The repo's rule 6 allows extracting non-PowerPC code from the user's own `orig/` at build time in narrow cases; it would need the coordinator's review and an entry in `config/G4SE01/blobs.txt`. Nothing here has been decided; option 1 avoids the question.

### Script command set (from `FUN_0202dfc8` and its jump table at `0x0202E10C`; byte meanings **inferred**, branches and argument sizes **read from the code**)

Each track keeps a script pointer, a wait counter, a call stack (4 bytes per entry) and per-track parameters. Each frame the wait counter drops by the song tempo; while it is not positive the interpreter reads the next byte `b`:

| Byte | Arguments | Meaning |
|---|---|---|
| `0x00`-`0x5F` | none | note `b`, reusing the last length and velocity |
| `0x60`-`0xBF` | length (variable-length number: one byte, or two if the first has bit 7 set, giving `(b0 & 0x7F) << 8 | b1`), velocity byte | note `b - 0x60`, and remember that length and velocity. The note's wait is `length * 150`. |
| `0xC0` | none | rest, same length as last rest |
| `0xC1` | length (variable-length) | rest with a new length |
| `0xC2` | 1 byte | program: stores the byte at track+`0x42`, the entry inside the current instrument bank |
| `0xC3` | 1 byte | stores at track+`0x4B` (copied into each new voice; meaning **todo**) |
| `0xC4` | 1 byte | stores at track+`0x52` (voice priority or class: passed to the voice allocator) |
| `0xC5` / `0xC6` | none | first release all voices of the track (`FUN_0202df80`), then set track+`0x49` to 1 / 0 (tie on / off: with tie on, consecutive notes reuse one voice) |
| `0xC7` | 1 byte | instrument bank: sets track+`0x40` to the byte, track+`0x42` (program) to 0, and points the track at that bank's instrument table in the song data |
| `0xC8` / `0xC9` | none | set track+`0x53` to 1 / 0 (whether a note advances the wait counter) |
| `0xCA` | 1 byte | if sound is enabled, calls `FUN_0202f0a0(track, byte)` (an event hook, **todo**); otherwise skips the byte |
| `0xD0`-`0xDF` | 3 or 4 bytes | portamento or slide setup (flags in the low nibble, target note, rate, optional extra byte) |
| `0xE0` | 1 byte | track+`0x4D`: track volume (a factor in the voice volume, see below) |
| `0xE1` | 1 byte | track+`0x4F` |
| `0xE2` | 1 byte | track+`0x50` |
| `0xE3` | 1 byte | track+`0x4C` (passed into each new voice) |
| `0xE4` | variable-length | song tempo (song+`0x30`) |
| `0xE5` / `0xE6` / `0xE7` | 1 byte | track+`0x10` / `0x14` / `0x18` (envelope or gate parameters, **todo**) |
| `0xE8` | none | cancel portamento |
| `0xE9` | 1 byte | track+`0x51`: note transpose (added to every note) |
| `0xEA` | 1 byte | song-level value at +`0x40` (bank selector, **todo**) |
| `0xF0` | `u16` | jump to song base + offset |
| `0xF4` | `u16` | call: push the return address, jump to song base + offset |
| `0xF8` | track index, `u16` | start another track of the song at that offset, copying the current track's parameters (+`0x40`, `0x42`, `0x4B`-`0x53`) |
| `0xFF` | none | return from a call, or end the track if the call stack is empty |
| all others | none | ignored |

This matches the bytes in `sound_data` (`c2` programs, `e0`/`e9` settings, `f4`/`f0` calls and jumps, `f8` track starts, `ff` ends). The set is small enough that a DS player can implement it fully; the open items are the parameter meanings marked **todo**, which the voice and envelope code (`FUN_0202d9c0`, `FUN_0202d72c`) defines.

### Voice model (from `FUN_0202d72c`, `FUN_0202d3a8`, `FUN_0202d418`, `FUN_0202d488`; **inferred**)

- **Four voices**, one per hardware channel, 0x78 bytes each. Byte 0 of a voice is its channel type: 1 and 2 = square, 3 = wave, 4 = noise. Byte 1 is the state: 0 free, 1 sounding, anything else releasing.
- **Pitch.** Note number + 0x30 minus the instrument's base note, clamped to 0..120, indexes a table of GBA period values (a `u16` table for the square and wave channels, a byte table for noise's shift and divider). So there are 120 note steps and no software pitch bend beyond the portamento commands (`FUN_0202d598` does the sliding).
- **Envelope.** An instrument's envelope is a list of 4-byte points: a `s16` duration in frames and a `s16` level; the level is interpolated linearly over the duration (`FUN_0202d418`); a negative duration ends the list.
- **Volume.** A product of the note's velocity, the track volume (`0xE0`), the track expression (+`0x4E`), the song's master values and the instrument volume, scaled to 4 bits for square and noise, and to 0-4 for the wave channel's output shift. Square and noise use the hardware envelope register to ramp between frames: initial volume, direction, step time.
- **Pan.** The voice's pan value (`0x40` = center) decides which of the left and right output bits of the master mix register are set for its channel.
- **Duty.** A square voice may have a duty list (a count, then one 2-bit duty per frame) written to the duty bits each frame, so the duty animates.
- **Release.** After note-off the wave channel decays by a factor per frame; square and noise let the hardware envelope fade.

All of this maps to the DS sound unit (volume 0-127, per-channel pan, 7 duty values for PSG), with the 4-bit volume and 4-step wave shift scaled up. The two things that do not map one-to-one are the **hardware envelope** (emulate it in software at 60 Hz, or approximate it with the DS's volume register stepping once per frame) and the **GBA period tables** (convert each period to a DS frequency, which is straightforward since both use a divider from a fixed clock).

## Where the GBA program builds its screens (first pass; **inferred** from the decompile with literal pools resolved, `orig/agb/client_main_resolved.c`)

The host sends no tilemaps, so the program composes each screen itself. It works in RAM buffers and copies them to VRAM once per frame.

**Per-frame flow**
1. The main loop (`FUN_02026890`) builds the key word, then `FUN_02025f78` parses the incoming record: it checks the byte-sum checksum (byte 0 against bytes from word 2 on, `(size - 2) * 4` of them) and decodes the header: bits 28-31 kind, 24-25 size select, 22-23 mode, 18-20 valid count, 16-17 player, 12-15, and bits 8-11 as four mark flags. This matches the host's `cls_804AA858Sub11C` bit fields.
2. Screen-state functions update the buffers (HUD counter, text, sprite list, scroll values).
3. The **VBlank handler** `FUN_02027aa4` copies the buffers with DMA:
   - the sprite attribute list to OAM (`0x07000000`, 256 bytes); sprite-tile pieces for animated sprites (16-byte blocks) into OBJ VRAM;
   - 2 KB of **message-window tilemap** from `0x02031000` to `0x0600C000` and from `0x0203E000` to `0x0600E000` (the two screen blocks the host's message files also target);
   - the BG and OBJ palettes from shadow buffers (128-word copies to `0x05000000` and `0x05000200`);
   - a 512-byte strip from `0x03003CA0` to `0x06009000` (a screen-block region; purpose **todo**);
   - the BG scroll registers (BG2 and BG3 horizontal and vertical offsets and the blend registers), including a per-scanline DMA (control word `0xA2600001`, HBlank timing) into the scroll registers for line effects.

**Screens built in small routines**
- **Init** (`FUN_020264c0`, `FUN_020264f8`, `FUN_020265a4`): clear `0x0600A000` to `0x0600FFFF`, copy base tilemaps and the BG palette, set `BG0CNT = 0xD400` (priority 0, screen base 20 at `0x0600A000`, 64x64 text map).
- **Two-digit counter** (`FUN_0202b1cc`, `FUN_0202b0ec`, `FUN_0202b114`): splits a number with divide and modulo by 10, copies each digit's 32-byte tile from digit tables in EWRAM (`0x0203AC00`, `0x0203AE00`) into BG tile slots at `0x060061C0`, `0x060063C0`, `0x060061E0` and `0x060063E0`, and writes the tilemap entries (`(palette bank + 6) << 12 | tile`) at `0x0600A800` and `0x0600A840`.
- **Glyph and tile composers** (`FUN_0202bc58`, `FUN_0202bc9c` with 1,630 bytes, `FUN_0202c614`, `FUN_0202b718`): build tile graphics in the BG tile area from `0x06006000` and `0x06006980` onward, one 32-byte tile at a time. `FUN_0202bc9c` is the **message text renderer** (see below); the other three are its helpers (**inferred**).
- **File upload handlers** (`FUN_02026da0`, `FUN_02026f3c`): receive kind 6/7/8 records, test the destination address (`0xFFFFFFFF` ends the batch, the palette and tile addresses decide where Yaz0 output goes), run the BIOS decompressor, and send the ack byte.

**What this means for the DS client**
- The screens are **small routines over RAM buffers**, not a tilemap engine, so reimplementing them is bounded: the counter, message window, sprite list, scroll and palette handling.
- The DS can use the same pattern: shadow buffers in RAM, copied during VBlank with DMA (DS DMA works the same way for VRAM copies).
- The **per-scanline scroll DMA** needs a DS HBlank DMA with the same registers; the DS has the equivalent.
- Still unknown: how the **layer mask word** and the record's sprite words become the map and item screens. There is no large tilemap composer: the background looks like a static image (tile indices copied at init from the program's own data, tiles from the uploaded `bg_*_sch`) and the changing parts are sprites. The state dispatcher (state byte at +`0x29`, values 5-13) is the place to confirm this.

### Message text renderer (`FUN_0202bc9c`, **inferred** from the control codes it tests)

Messages arrive as record kinds 10, 11 and 12 (message words, byte-swapped halfword pairs) and are stored as an array of `u16` characters at `0x030025A0`. The renderer reads them one code at a time and draws glyph tiles into rows at `0x06006980` and `0x06006B80` (the two tile rows of a text line; 28-code lines). Codes that are not glyphs:

| Code | Meaning (inferred) |
|---|---|
| `0xFFFF` | start of message: reset the renderer and clear the tile area (`FUN_0202b718`) |
| `0xFFFD` | end of page; if the next code is `0xFFFC`, end of message |
| `0xFFFE` | line break |
| `0xFFF1`-`0xFFF8` | text style or color change (sets a style index, 1, 3, 5, 7 for the first four) |
| `0xFB00`-`0xFB04` | style or icon states (0, 11, 12, 13, 14) |
| `0xFFB0`, `0xFFB1` (and `+2`) | button prompts (values depend on the text-window size) |
| `0xFE00`-`0xFE5F` | four 32-value ranges storing parameters in a 4-byte table at `0x03005C28` (value 0-31 each) |

So the DS client needs a glyph renderer from the same `moji_*_sch` font tiles (uploaded to `0x02038000`), a code interpreter with this small set, and the page and line logic. The record kinds already carry everything it needs; no new data format is involved.

### Screen states: what the GBA does for each record kind (from the dispatcher in `FUN_02026890`; **inferred**)

The record kind is the GBA's screen state (byte +`0x29` of its parse state). A jump table at `0x02026A0C` handles kinds 5-13; anything else, which means kind 14, takes the default path.

| Kind | Handler (in `FUN_02026890`) | What it does (inferred) |
|---|---|---|
| 5 | `0x02026A30`: calls `FUN_02029220`, `FUN_02028F40` | normal play frame: update sprites, scroll and HUD |
| 6 | `0x02026B38` | start of a file upload: remembers the flag word and destination address |
| 7 | `0x02026B9C`: calls `FUN_02026F3C` | file data record: copy words into the upload buffer |
| 8 | `0x02026BC0`: calls `FUN_02025DB0`, `FUN_02026F3C`, `FUN_02026DA0` | last data record: finish, decompress to the destination, ack |
| 9 | `0x02026CF6` (the common tail) | idle: call `FUN_0202724C` (display-enable bits) |
| 10, 11, 12 | `0x02026BF8`, `0x02026C30`, `0x02026C68` | message start, continue, last: feed the text renderer; 12 acks the message |
| 13 | `0x02026CEC`: calls `FUN_0202C614` | idle with a tile-buffer step |
| 14 (default) | `FUN_0202724C` | spectator frame: sets the display-enable bits for the player with no character |

Kind 14 is therefore **the same record as kind 5, sent when the player's bit is clear in `mPlayerMask`**; the GBA handles it with the display-control routine only. The two big pieces of behavior on the GBA are the **upload** (kinds 6-8) and the **message window** (10-12). Everything else is drawing the record's sprites over a static background. That matches the small amount of screen code found earlier.

### Sprite pipeline (read from `FUN_02028F40` and its callees; **confirmed in outline**)

Each normal record (kind 5) carries two lists of 19 sprite words (8 bytes each on the GBA side: the word and an extra word) plus four player marks. Every frame the GBA turns them into OAM entries:

1. **Scroll** (`FUN_02029220`): copies the record's scroll x and y into the scroll variables for the layer the record selects.
2. **Sort** (`FUN_02028F40`): bubble-sorts each list by a depth key (`FUN_02028210`: the sprite's 2-bit priority, valid only if the sprite's layer bit is set in the record's 4-bit layer mask) and breaks ties by the first byte. It then merges the two lists in order, skipping hidden entries (a word whose bits 8-16 equal `0x180`, which is what the host writes for a hidden sprite: x low byte `0x80` with the x-high bit).
3. **Four player marks first** (`FUN_02028630`, 1,196 bytes): the first four entries are drawn by a dedicated routine (the other players' position markers).
4. **Regular sprites** (`FUN_02028E7C`): the sprite word's kind group, `(byte 3 & 0x3F) >> 3`, picks the sprite file already uploaded in EWRAM: 0 and 1 use the table at `0x02018E00` (`enemy_both2_sob`), 2 uses `0x02021000` (`enemy_both_sob`), and 3 and up go to `FUN_02028B44` (the player-sprite path, whose table is `player_sob` at `0x02010000`).
5. **Cel lookup and OAM emission** (`FUN_02028254`, 830 bytes): the sprite's 10-bit id indexes the file's cel table (the id is clamped to the count); each 6-byte cel entry is copied into the OAM shadow (8 bytes per slot at `0x03004900`) with the sprite's position added. It handles flips, and for some kinds it builds **rotation and scaling** on the fly from a sine table (so the stored cels need no affine data): scaled sprites use the double-size flag and a 3/4 or 3/2 scale. The shadow has room for 128 slots (counter at `0x0300151E`); once full, further entries are dropped.
6. The VBlank handler copies the shadow to OAM.

So the GBA's screen is: static background, up to 128 sprite entries composed from cel tables, a four-digit HUD counter and the message window. There is **no map or item screen composer**; those are made of sprites and background tiles the host selects through the record's sprite ids and mask word.

**What the DS client needs from this:** the sort and merge (small), the cel lookup (a table walk), flips and the on-the-fly rotation and scaling (a sine table and a few multiplies; the DS has the same affine hardware), and the OAM budget. The DS OAM holds 128 entries per engine like the GBA, and the second DS screen could take its own list.

## The GBA program (read from the Ghidra decompile, `orig/agb/client_main.c`)

`client_thread.bin` is a standard multiboot ROM. The first stage (0xC0-0x15B) waits for the host's tick word in `JOY_RECV`, compares it with the word at `0xC8`, then calls BIOS `LZ77UnCompWram` on 44,440 bytes at `0x02000268` into `0x02025800` and jumps there. The unpacked image (`orig/agb/client_main.bin`, git-ignored) is a second ROM-style image with game code `g4se01`. All addresses below are in that image (base `0x02025800`).

### Byte order (confirmed)

The wire carries each word as the host's four bytes in memory order (big-endian). The GBA reads that as a little-endian word, so every word is byte-swapped between the two sides. Host `0x04000000` is `0x00000004` on the GBA; host `0x02000000` and `0x03000000` are `2` and `3`. The host's top byte (`mTransfer[3]`: record kind in the high nibble, size select in bits 1-0) is the top byte of the GBA's word.

### JOY interrupt handler (`FUN_02025cfc`)

Reads `JOYCNT` and dispatches: bit 2 (host read `JOY_TRANS`) to the send-complete step `FUN_02025c20`; bit 1 (host wrote `JOY_RECV`) to the receive step `FUN_02025a8c`; bit 0 (JOY reset command) to `FUN_02025ccc`, which puts the program's game code into `JOY_TRANS`, sets `JOYSTAT` to `0x20` and starts the handshake at state 1.

State lives in one struct: byte 0 = phase (0 handshake, 1 data), byte 1 = handshake state, byte 4 = data state, byte 5 = byte counter.

### Handshake as the GBA sees it (confirmed)

| State | Event | Action |
|---|---|---|
| 1 | host read the game code | go to 2 |
| 2 | host wrote a word equal to the expected code (struct+0x14) | `JOYSTAT = 0x30`, store it, go to 3. A different word drops the link (`JOYSTAT` 0, state 0). |
| 3 | host wrote `4` (host `0x04000000`) | send packet word 0 (struct+0x18), go to 4, counter = 4 |
| 4 | host read a word | send the next of 8 words (struct+0x18..0x37). After the eighth: if struct+0x1b is set go to 5, else enter the data phase |
| 5 | host wrote a tick word | store and echo it in `JOY_TRANS`, go to 6 |
| 6 | host read the echo | enter the data phase |

This matches the host's steps one-for-one, so the doc's handshake section holds.

### Data phase (confirmed in outline)

Each received word is looked at as `w >> 28`:
- `w == 2`: start receiving the 8-word host packet (command 2). `w == 3` (command 3): the link drops, as after any unexpected word, and the host has to reset and handshake again.
- kinds 5 to 14: the first word of a record. Bits 25-24 pick the record size from the table at `0x202F3F0`, bytes `1A 18 10 0C` words. The GBA stores that many words into a buffer, then sends the key word.
- kinds 1-4 are ignored by the receive step.

The receive handler's jump table on the data state (12 entries at `0x02025B14`): 0 = new word (above), 2 = the host's packet, 5, 7, 11 = the rest of a record; every other state drops the link. A read by the host in data state 0 also drops it. Command 2's eight words are collected, sent back with the GBA's own byte 2 and word `0xC` kept, and committed once all eight are read.

After a JOY boot (byte at `0x020000C4` non-zero) the GBA's packet starts as: byte 0 = that boot mode, byte 1 = the client id at `0x020000C5`, byte 2 = the cartridge header byte `0x080000B2`, byte 3 = 1 (so the handshake includes the tick), word 4 = the tick the host patched at `0xC8`, word `0xC` = the cartridge's game code, the rest 0. The expected game code is the header's, i.e. the disc ID the host patched in.

### Key word, as the GBA builds it (confirmed, `FUN_02026890`, once per main-loop pass)

`word = crc8 << 24 | flag << 23 | keys << 8 | counter`, in GBA order, with the CRC (`FUN_02025a1c`, same algorithm as the host's `fn_803006E8`) over `keys | flag << 15`. After byte-swap this gives the host layout in the table above: bits 8-9 R and L, bit 15 = the flag (a bit of a status byte at struct+0x4A, **meaning todo**), bits 16-23 the eight low buttons. **Bits 24-31 on the host side are the GBA's acknowledgement byte.** The host reads it as `client->mKeys >> 24`: `2` = the file just sent has been received and decompressed, `3` = the message just sent has been shown (see Record kinds). The GBA sets it to 1 after each pass. `keys` is a 10-bit button state, not the raw register.

### Everything else

The remaining ~37 KB is the UI: sprite and OAM management, map and item screens, tile decompression, sound. Function-level naming is **todo**; the main loop `FUN_02026890` calls `FUN_02025f78` (1,272 bytes) and then a dispatcher keyed on a state byte at struct2+0x29 (values 5-13), which looks like the screen state machine.

## For the DS client

- Keep layers 3 and 4 as the logical contract; transport changes to Wi-Fi frames, one record out and one key word back per frame, with the tick echo as the liveness check.
- The host uploads the GBA's graphics and sound after the handshake (see Record kinds and asset upload). On Wi-Fi this becomes a one-time bulk transfer per DS; check its size and time against the original (JOY Bus is slow, so the original is the worse case).
- A DS has no JOY status flags: a message per transfer replaces the `0x10`/`0x20`/`0x02`/`0x08` flow control. The "GBA is ready" decisions in the host code (`field_0xd8`/`field_0xd9`) are where a link backend plugs in.
- The checksum and CRC can be reused unchanged, or dropped on a reliable transport. Keep them while the host code is shared.

## Next

1. Name the screens and their record kinds from the dispatcher at struct2+0x29 and `FUN_02025f78`; read the data-state jump table.
2. Name the fields of the 0x20-byte packet and the record's header from both sides.
3. Read `FUN_02028630` (player marks), `FUN_02028B44` (player sprites) and `FUN_0202724C`; name the remaining sound parameters (`FUN_0202f0a0`, the `0xC3`/`0xE1`-`0xE7` bytes, the portamento commands); decode `bg_a_spl`, the `_ura_` palettes and the BG animation files; find where the program builds the BG screen data.
4. Locate the GBA's Yaz0 routine.
