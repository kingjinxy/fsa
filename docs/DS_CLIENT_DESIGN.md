# DS client design (draft)

Builds on `GBA_LINK_PROTOCOL.md`. Target: retail Wii (libogc) host, real DS/DSi client. Nothing here is tested on hardware yet.

## Core idea: the DS pretends to be a GBA at the SDK seam

The game code calls the GBA only through six SDK functions: `GBAInit`, `GBAReset`, `GBAGetStatus`, `GBARead`, `GBAWrite`, `GBAJoyBoot` (counts in `src/game/*.cpp`: 11 GetStatus, 6 Read, 6 Write, 3 Reset, 1 JoyBoot, 1 Init). Everything above them (client thread, record builders, upload queue, CRC, byte order, slot logic) stays as it is.

So the port adds one table, `slot -> backend`, under those six functions:

| Backend | What `GBARead/Write/GetStatus` do |
|---|---|
| SI (GBA) | The original JOY Bus code, through libogc's SI. |
| Wi-Fi (DS) | Carry the same words the JOY Bus would, a whole record per message (see Wire format). |

Why this and not a new record format: the host keeps its timing, its byte swapping and its retry logic untouched (Faithful behavior), the diff stays small (Ponytail), and the spec already describes exactly these words. The DS client is then "a GBA program that reads words from Wi-Fi instead of the JOY port".

`GBAJoyBoot` on a Wi-Fi slot is different: it does not send the image over the link. The DS already runs the client (see Boot).

## Wii side

- `link_backend`: per slot, kind (none / SI / Wi-Fi) and a connection handle. The `GBA*` wrappers dispatch on it. The slot rule from `WII_PORT_PLAN.md` applies: a GBA takes the slot of its controller port; a DS takes the lowest free slot, in order of connection.
- Wi-Fi session manager: advertises the session, accepts DS joins, keeps one connection per DS, reports join and drop to the backend table.
- Status words: `GBAGetStatus` on a Wi-Fi slot answers from the last message state (ready / receive-pending / send-pending), so the host's `field_0xd8/d9` decisions work unchanged.
- The SDK-name layer over libogc (see `WII_SDK_SURVEY.md`) is separate and comes first. This backend is built once the GC code runs on Wii.

## Wire format (Wii <-> DS)

Each `GBARead`/`GBAWrite` moves only 4 bytes, and one GBA takes about 54 transfers a frame (Dolphin), so one
round trip per call won't work over Wi-Fi. During the data phase a whole record goes out in one message and the key
word comes back; the Wii answers the per-call status checks from what it last received. Where to group the words (in
the wrappers or in the client thread) is not decided. The handshake happens once and can stay call by call. Words are sent as the host holds them (big-endian); the DS does the same swap the GBA does. All lengths follow from the spec.

| Msg | Dir | Payload | Replaces |
|---|---|---|---|
| `HELLO` | DS->Wii | client version, DS/DSi flag | JOY status `0x00` reply (device type `0x40000`) |
| `RESET` | Wii->DS | none | JOY `0xFF` |
| `READ` | Wii->DS | word count (1-26; handshake) | JOY `0x14` |
| `READ_REPLY` | DS->Wii | the words (key word, handshake words, tick echo) | JOY `0x14` data |
| `WRITE` | Wii->DS | words (record, game-code reply, command `0x04000000`, asset chunk) | JOY `0x15` |
| `ACK` | DS->Wii | status bits | JOY `0x15` status |
| `PING` | both | none | liveness; the tick echo remains the real check |

Sizes: the biggest record is 26 words (104 bytes), so one frame. The asset upload (about 93 KB compressed for one stage, see the spec) uses the same `WRITE` in chunks and is a one-time cost per DS, at Wi-Fi speed well below the JOY Bus time (about 16 s, my estimate).

Reliability: the host already retries and checks CRC and tick. Keep both. If the transport is unreliable (multiboot frames, unacked), add a sequence number in the header so a repeated `WRITE` is not applied twice.

## Boot (the riskiest part)

A retail DS only accepts **signed** Download Play programs, and ours isn't signed. To send it to a stock DS, the
Wii has to go through HaxxStation (needs the user's *DS Download Station Vol. 1*, US); FlashMe units take it
directly (`wii-ds-rom-sender` README). Development uses a flashcart instead: no boot step, direct wireless with the
Wii as host.

With Download Play:

1. The Wii makes itself visible to DS Download Play and serves one image (the client .nds).
2. The user starts Download Play on the DS; the DS downloads and runs the client.
3. The client joins the Wii's session and sends `HELLO`.

Unknown, to settle with the spike on real hardware (`WII_PORT_PLAN.md` step 1):
- Can libogc's `wd` driver host a Download Play beacon at all (it needs `IOS_Ioctlv` calls with no wrapper)?
- Does a retail DS/DSi accept a Download Play image hosted by the Wii?
- After boot, does the client keep the same wireless link, or re-join through dswifi? The wire format above does not depend on it; only the transport underneath does.

If hosting does not work, the fallback is that the user launches a pre-installed client (flashcart or homebrew), and the Wii side is unchanged apart from the boot step.

### Found on GitHub (2026-12-23, read from READMEs and source; nothing tried)

- `FIX94/wii-ds-rom-sender` (MIT, last pushed 2017): Wii homebrew that serves `.nds` files over Download Play through
  `/dev/net/wd/command` (`IOS_Ioctlv`). Answers "can the Wii host it".
- `ATEMVEGETA/Wii-DS-Link`: unofficial melonDS and Dolphin builds that link to each other, Download Play included,
  by its README; tested there with other games only.
- Also: `LiEnby/wireshark-download-play` (packet dissector), `tarikbc/dsbeam` and `Jameswill-Winsock/airkiosk` (hosts on other hardware).

## Exchange over a lossy link (2026-12-28)

Measured (original DS, one DS, standing still): with every command sent 4 times 3 ms apart, about a quarter go
unanswered; 87 % of the gaps are 1-2 frames, the longest seen was 9 (150 ms). So the game cannot wait for a DS
on each frame:

- The Wii answers the game's `GBARead`/`GBAGetStatus` from the last state it has from that DS.
- The DS numbers each button change and puts the unacknowledged ones (up to 6) in every reply; each command
  carries the last number the Wii took (`tests/ds_wireless/ds/common/events.h`). No change is lost, but one can
  arrive late. That differs from the cable.
- Link test 21 sent one change per reply and was too slow: 19 % of 570 changes arrived more than 10 frames late,
  the worst 42. Link test 22 sends all of them: of 1374 changes 69 % arrived within 2 frames, 8 % more than 10 late,
  the worst 26. Link test 23 also rewrites the waiting reply as soon as a button changes: 94 % within 2 frames
  and 1 of 583 more than 10 late, against 69 % and 49 of 750 without, alternating in one run. Several can then arrive together, so the
  port has to hand them to the game one per frame.

Open: the Wii-to-DS direction (records and assets) needs the same acknowledgement; several DSes are unmeasured.

Link test 24 added the other direction (a 104-byte record a frame, up to 4 unacknowledged in each command,
`records.h`): all 17885 arrived in order and undamaged, 63 % in the frame they were made, 84 % within 2,
1.5 % more than 10 late. Button delays and command loss did not get worse. But the Wii test sends only about
50 commands a second (DS clock), not 60, so its "frames" are about 20 ms; sending needs its own thread.

Tests 25-27: the Wii now sends from its own thread, 60 commands a second, each 4 times 3 ms apart (the best of
three ways tried in test 26). With 4 records of 104 bytes or 8 of 48 bytes a command (test 27, channel 7), the DS
got 93 % of 11008 records within 2 frames, 9 more than 10 late, none damaged. Whether the larger window helps is
not shown. Unanswered commands ranged from about 20 % to 40 % between runs.

## DS client structure

Written from the spec as C with libnds and dswifi; no GBA code or assets are copied (CLAUDE.md rule on derived material). Modules:

| Module | Job | Spec section |
|---|---|---|
| `net` | Wi-Fi join, message framing, reply to `READ`/`WRITE` | this doc |
| `joy` | The GBA's JOY handler as a state machine: status flags, handshake (game code, disc ID, `0x04000000`, packet, tick echo), record buffer | Boot and handshake, Data phase |
| `keys` | Build the key word (keys, counter, flag, CRC-8 0xCD, ack byte) from DS input | Key word |
| `assets` | Receive `.szs` files, Yaz0-decode into RAM, place palettes, tiles, sob tables | Record kinds and asset upload, Asset formats |
| `screen` | Screen state per record kind (5-14), BG setup, scroll, HUD counter | Screen states |
| `sprites` | Sorted and merged 19+19 lists, cel lookup, flips, on-the-fly affine, 128-slot OAM shadow, player marks | Sprite pipeline |
| `text` | Message renderer and control codes | Message text renderer |
| `sound` | Script interpreter and voices, mapped to DS channels | GBA sound driver |

Differences from the GBA to handle:
- The screen is 256x192, not 240x160: centre the GBA picture (or use both screens). BG and OBJ tile and palette formats are the same (4bpp, BGR555); the OAM entry format and 128 sprites are the same.
- Per-scanline scroll: the GBA uses DMA to scroll registers; the DS has HBlank DMA, same idea.
- Sound: the GBA PSG is unreachable in DS mode. Squares on DS PSG channels 8-13, noise on 14-15, the wave table as looped PCM8 (inferred, untested). Plan: port the driver's script and voice logic to C and replace the register writes (spec option 1).
- Input: DS keys map one-to-one onto the GBA's; touch is ignored.
- The DS has no JOY status flags; the `joy` module sets them from message state.

## The GBA program on the DS (2026-12-30, replaces the C rewrite above; not yet run on hardware)

The DS program (`ds/`) runs the game's own GBA program (USA `G4SE01`: 33,436 bytes, unpacks to 44,440 at 0x02025800),
which the game sends it at run time as it does a GBA. Nothing of it is in git or in the DS program.

- **Memory**: GBA RAM 0x02000000-0x0203FFFF is at the same address (our ARM9 code is linked from 0x02040000), GBA fast RAM is
  the shared 32 KB at 0x03000000 (so the ARM7's program is linked at 0x03800000), sprite tiles go to 0x06400000. The program's
  constants are patched once it is unpacked (`patch` in `ds/arm9/source/gba.c`): I/O registers point to a RAM copy that is
  applied at each vertical blank, its BIOS calls to our functions, its waiting loop to `gbaWait`.
- **Picture**: 240x160 at (8, 16) of the top screen, held in window 1. The bottom screen has the link's state.
- **Sound**: the four PSG channels on the DS's own (`ds/arm7/source/sound.c`), envelopes, lengths and sweep at 256 Hz.
- **Wii to DS**: a byte stream of what the game does to its GBA (`ds/common/shared.h`), in the link command after the button
  acknowledgements (byte 26 on): `{channel, n, position (2), session, 0, n bytes, padded to even}` ..., ended by a 0. Repeated until
  the DS's reply gives a position past it. 4 KB may wait per DS; then the game's port thread waits.
- **Only changes** (2027-01-01): an update (12 words or more) goes as a bit for each word and the words that differ from the
  update before (`OP_CHANGES`, `takeWords` in `ds/common/shared.h`), unless the whole one is as short. Both ends start from zeros at
  `OP_BOOT`. Commands say 'C' where they said 'B', so a DS still running an older program doesn't take them.
- **DS to Wii**: a 30-byte reply: button changes as before, then the stream position (2) and session (2). Each change also has
  the program's answers: bits 12-13 key word's low bits (2 a file is in, 3 a message is in), 14 it dropped the link, 15 text shown.
- **Pretend GBA** (`src/wii/ds_gba.c`): still answers the game at once. `GBAJoyBoot` returns when the DS has the program. File and
  message acknowledgements now come from the DS, so the game waits for it. A DS that kept its session resumes; a restarted
  one gets the program again.
- **Not like a GBA**: no serial timeout of its own (the radio has gaps; the Wii decides), ARM9 speed, sound is approximate.

## Status

2026-12-23: `ds/source/joy.c` (the link core) is written and passes `tests/ds_joy/run.sh`; `ds/` builds `fsa_client.nds` with
`make` (buttons only, no Wi-Fi). Next: the message transport, then assets and drawing.

## Wireless driver on the DS (2026-12-27)

The BlocksDS toolchain couldn't be downloaded, so the client uses calico 1.2.0's `mwl` driver (under devkitPro's
libnds) in local-guest mode. What `tests/ds_wireless` needed on top of it, against a Wii host (original DS):

- Set up calico's packet buffers itself (only calico's wireless manager does).
- Associate with a 32-byte SSID of the beacon's game ID and stream code (else refused, status 12).
- Wrap `_mwlMgmtMakeAssocReq` to set the short preamble capability (else status 19).
- The Wii's `RECV_FRAME` didn't deliver the DS's ordinary data frames, so the link uses multiplayer exchanges: a
  patched copy of `mwl_rx.c` takes the Wii's command frames (`0x1008`), a wrapped `_mwlMlmeHandleAssocResp` keeps the
  assigned ID, and replies are written to the radio's reply buffer.

Measured on an original DS (link test 12): the link holds, but the radio answers only about 42 % of the 60
commands a second; every one it answers reaches our code. Open. The test app also updates itself over the
link (X: `sd:/fsa_wltest.nds` on the Wii, about 60 s).

## The port as Download Play host (2026-12-30)

`src/wii/ds_host.c` (USA `G4SE01` port): with `sd:/fsa/ds/program.bin` present, the port serves the Download
Station client over Download Play (ported from `wii-ds-rom-sender`), then `program.bin` (our program in
HaxxStation's wrapping) through it, then hosts the link test's session (several DSes: see below). `tools/ds_pack.py` makes `program.bin` and `menu.bin`, LZO-compressed; also
needs `sd:/haxxstation.nds`.

Works on hardware (2026-12-30, one run inside the game, IOS58, compressed files): station client 22.4 s, our program
12.5 s, then linked, with a GBA polled on port 1 throughout. About 60 game frames a second during both the
download and the link, judged from the 2 and 5 s log lines; no stutter seen. Not measured: event latency in the game.

Buttons only (2026-12-30): `src/wii/ds_gba.c` runs `ds/source/joy.c` on the Wii as a pretend GBA behind the wrapped
`GBA*` calls and `SIProbe`, so the game's own handshake, records and key words stay in memory and only button changes
cross the radio, one handed over per record. It answers the file (2) and message (3) acks and the text-finished flag at
once; the records themselves are dropped, so the DS shows no game picture. The DS takes the lowest empty port; unheard for a
second, it counts as unplugged. DS program: the link test built with `make PLAY=1`. In Dolphin with a fake radio: linked
as player 1, new game, walked in stage 0-0, unplug noticed. Not run on hardware yet.

Several DSes (2026-12-30, not run on hardware yet): up to four, each with its own state in `ds_host.c`, known by its
hardware address, so a returning DS gets its own port back. The linked ones share one command (`FSAW`, number, 0, `B`, then
the last button change taken for each radio channel 1-15), 60 a second, 4 copies 3 ms apart; downloads go in between.
A received frame is a 10-byte header (u16s: DSes that didn't answer, a time, how many replies, the size of each, how many
asked) and per reply: length, signal, channel, 0, data. From the link test's logs with one DS; the layout with several
replies is inferred. A command's last two bytes say whom it is for (one bit per channel, little-endian). While one
DS downloads the beacon's game listing stops, so others can't find the Wii until it is done.

Low priority: "PLEASE WAIT" and a progress bar on the GBA screen while a GBA that was switched off gets its files again.

## Milestones

1. Spike: the Wii hosts a local multiplayer session and a flashcart DS client joins it (round-trip time, losses).
   Download Play comes later.
2. Wire format over Wi-Fi with a stub client: handshake and key word round trip, checked against the spec.
3. Wii backend table and the six `GBA*` wrappers, with SI still working for GBAs.
4. DS client: `joy`, `keys`, `assets`, `screen`, `sprites`, `text`, until a stage A screen matches what a GBA shows (compare in mGBA running the original program).
5. DS sound.
6. Mixed GBA + DS session, slot rule, drop and join cases.
7. 8 players (game change, later).

## Open questions

- Latency: Wi-Fi round trip per frame versus the JOY Bus. Measure on hardware before changing the 60 Hz exchange; if one message per `READ` is too slow, batch `WRITE`+`READ` into one request.
- How many DSes one Wii can serve (decides 8 players).
- Ideas to come back to for more DSes: compressing what is sent, and pushing the radio harder (rate, more or
  better spaced copies).
- DSi and 3DS behavior in DS mode.
- Slot conflicts (see `WII_PORT_PLAN.md`).
- Spec gaps the client needs: `FUN_02028630` (player marks), `FUN_02028B44` (player sprites), `FUN_0202724C`, `bg_a_spl`, the palette address low bit, remaining sound parameters.

## A 256x192 picture instead of 240x160 (looked at 2027-01-01, not built)

- The view is the Wii's: `cls_804AA8D8` (`src/game/tu_8030AE84.cpp`) holds 0xF0 x 0xA0 around the player and keeps it inside the
  room. The same numbers say what counts as on screen for a player in a house (`fn_8030B110`, `fn_8030B084`, `fn_8030AF10`), so the picture would need a
  size of its own and the game keep 240x160.
- Sprites: the Wii already sends those a little outside the view (x to 0x140, y to 0xD0), enough for 256x192.
- Small rooms look made for the GBA's width: in the layouts looked at they are 15 tiles of 16 pixels, next to another room in the same 512x512 map. A
  wider view shows the neighbour or the void, so those rooms would keep a border.
- The GBA program's own parts are laid out for 240x160: text, counter, line effects, and probably how much of the map it draws.
  Each would need a patch to the program in memory.
- Stretching: the DS can't scale these backgrounds directly. It would take a second pass, and 1.07 x 1.2 isn't even.
