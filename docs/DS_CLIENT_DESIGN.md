# DS client design (draft)

Builds on `GBA_LINK_PROTOCOL.md`. Target: retail Wii (libogc) host, real DS/DSi client. Nothing here is tested on hardware yet.

## Core idea: the DS pretends to be a GBA at the SDK seam

The game code calls the GBA only through six SDK functions: `GBAInit`, `GBAReset`, `GBAGetStatus`, `GBARead`, `GBAWrite`, `GBAJoyBoot` (counts in `src/game/*.cpp`: 11 GetStatus, 6 Read, 6 Write, 3 Reset, 1 JoyBoot, 1 Init). Everything above them (client thread, record builders, upload queue, CRC, byte order, slot logic) stays as it is.

So the port adds one table, `slot -> backend`, under those six functions:

| Backend | What `GBARead/Write/GetStatus` do |
|---|---|
| SI (GBA) | The original JOY Bus code, through libogc's SI. |
| Wi-Fi (DS) | Turn each call into one request/reply message to that DS. The message carries the same words the JOY Bus would. |

Why this and not a new record format: the host keeps its timing, its byte swapping and its retry logic untouched (Faithful behavior), the diff stays small (Ponytail), and the spec already describes exactly these words. The DS client is then "a GBA program that reads words from Wi-Fi instead of the JOY port".

`GBAJoyBoot` on a Wi-Fi slot is different: it does not send the image over the link. The DS already runs the client (see Boot).

## Wii side

- `link_backend`: per slot, kind (none / SI / Wi-Fi) and a connection handle. The `GBA*` wrappers dispatch on it. The slot rule from `WII_PORT_PLAN.md` applies: a GBA takes the slot of its controller port; a DS takes the lowest free slot, in order of connection.
- Wi-Fi session manager: advertises the session, accepts DS joins, keeps one connection per DS, reports join and drop to the backend table.
- Status words: `GBAGetStatus` on a Wi-Fi slot answers from the last message state (ready / receive-pending / send-pending), so the host's `field_0xd8/d9` decisions work unchanged.
- The SDK-name layer over libogc (see `WII_SDK_SURVEY.md`) is separate and comes first. This backend is built once the GC code runs on Wii.

## Wire format (Wii <-> DS)

Small, fixed, one message per host call. Words are sent as the host holds them (big-endian); the DS does the same swap the GBA does. All lengths follow from the spec.

| Msg | Dir | Payload | Replaces |
|---|---|---|---|
| `HELLO` | DS->Wii | client version, DS/DSi flag | JOY status `0x00` reply (device type `0x40000`) |
| `RESET` | Wii->DS | none | JOY `0xFF` |
| `READ` | Wii->DS | word count (1-26) | JOY `0x14` |
| `READ_REPLY` | DS->Wii | the words (key word, handshake words, tick echo) | JOY `0x14` data |
| `WRITE` | Wii->DS | words (record, game-code reply, command `0x04000000`, asset chunk) | JOY `0x15` |
| `ACK` | DS->Wii | status bits | JOY `0x15` status |
| `PING` | both | none | liveness; the tick echo remains the real check |

Sizes: the biggest record is 26 words (104 bytes), so one frame. The asset upload (about 93 KB compressed for one stage, see the spec) uses the same `WRITE` in chunks and is a one-time cost per DS, at Wi-Fi speed well below the JOY Bus time (about 16 s, my estimate).

Reliability: the host already retries and checks CRC and tick. Keep both. If the transport is unreliable (multiboot frames, unacked), add a sequence number in the header so a repeated `WRITE` is not applied twice.

## Boot (the riskiest part)

1. The Wii makes itself visible to DS Download Play and serves one image (the client .nds).
2. The user starts Download Play on the DS; the DS downloads and runs the client.
3. The client joins the Wii's session and sends `HELLO`.

Unknown, to settle with the spike on real hardware (`WII_PORT_PLAN.md` step 1):
- Can libogc's `wd` driver host a Download Play beacon at all (it needs `IOS_Ioctlv` calls with no wrapper)?
- Does a retail DS/DSi accept an unsigned image?
- After boot, does the client keep the same wireless link, or re-join through dswifi? The wire format above does not depend on it; only the transport underneath does.

If hosting does not work, the fallback is that the user launches a pre-installed client (flashcart or homebrew), and the Wii side is unchanged apart from the boot step.

### Download Play signature: feasibility (2026-12-23, from GitHub sources + public DS knowledge; nothing tried)

Direct bypass of the stock-DS Download Play check is **not feasible for this project**:
- The firmware verifies a 1024-bit RSA signature (the 0x88-byte block in `attachsign-re` and the sender) over a
  SHA-1 hash of the program. No one has the private key: `attachsign-re` *attaches* a signature, it cannot create one.
  No publicly known flaw in the firmware check itself.
- HaxxStation does **not** break the firmware check. It sends the genuinely-signed Download Station program (firmware
  accepts it), then exploits a bug in *that program*: a crafted demo header writes 0x100 bytes over the station's own
  hash routine `rsa_GetDecodedHash` (0x02332C40) so its second-stage check fails open and our code runs.
- Conclusion: use the Download Station method. A direct bypass would need the private key or a firmware flaw, neither
  public. Not re-verified against GBATEK/DSiBrew (off-GitHub; ask before fetching).

### How seamless HaxxStation can be (2026-12-23, read from dspatch + the sender; nothing tried)

The genuine station program is sent verbatim (its signature must hold), so we cannot change its menu logic; we only
feed it the demo menu (`DemoMenu`, `DownloadStationPatcher`) and the demo payload that carries the exploit. Minimum
user steps on a stock DS, none removable by us:
- DS firmware: Download Play -> pick our host -> confirm download.
- Station: tap our single demo entry (no documented auto-launch flag in the menu format).
- Then our exploit runs and boots the game immediately: no "press start", no extra menu.

So "boots right away" is already true *after* the demo tap. We make the one entry unmistakable (banner, name) but
cannot drop the firmware steps or the single station tap without either a different signed first-stage with auto-launch
(none known) or FlashMe (which skips the station entirely but needs a permanent DS mod). FlashMe is fewer steps at the
cost of modding; HaxxStation is no-mod at the cost of one station tap.

### Found on GitHub (2026-12-23, read from READMEs and source; nothing tried)

- `FIX94/wii-ds-rom-sender` (MIT, last pushed 2017): Wii homebrew that serves `.nds` files over Download Play through
  `/dev/net/wd/command` (`IOS_Ioctlv`). Answers "can the Wii host it".
- A stock DS checks a signature on the downloaded program. Unsigned programs need a DS flashed with FlashMe, or
  HaxxStation (the sender implements it): the user supplies the US "DS Download Station - Volume 1" ROM, the DS
  downloads that signed program first and picks ours from its menu. The ROM is a game file: never in git.
- Unchecked: HaxxStation on DSi and 3DS; whether the sender builds with today's libogc.
- `ATEMVEGETA/Wii-DS-Link`: unofficial melonDS and Dolphin builds that link to each other, Download Play included,
  by its README; tested there with other games only.
- Also: `dg4l/attachsign-re` (attaches, cannot create, signatures), `LiEnby/wireshark-download-play` (packet
  dissector), `tarikbc/dsbeam` and `Jameswill-Winsock/airkiosk` (hosts on other hardware).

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

## Status

2026-12-23: `ds/source/joy.c` (the link core) is written and passes `tests/ds_joy/run.sh`; `ds/` builds `fsa_client.nds` with
`make` (buttons only, no Wi-Fi). Next: the message transport, then assets and drawing.

## Milestones

1. Spike: the Wii hosts Download Play and a DS runs a hello client (decides Boot).
2. Wire format over Wi-Fi with a stub client: handshake and key word round trip, checked against the spec.
3. Wii backend table and the six `GBA*` wrappers, with SI still working for GBAs.
4. DS client: `joy`, `keys`, `assets`, `screen`, `sprites`, `text`, until a stage A screen matches what a GBA shows (compare in mGBA running the original program).
5. DS sound.
6. Mixed GBA + DS session, slot rule, drop and join cases.
7. 8 players (game change, later).

## Open questions

- Latency: Wi-Fi round trip per frame versus the JOY Bus. Measure on hardware before changing the 60 Hz exchange; if one message per `READ` is too slow, batch `WRITE`+`READ` into one request.
- How many DSes one Wii can serve (decides 8 players).
- DSi and 3DS behavior in DS mode.
- Slot conflicts (see `WII_PORT_PLAN.md`).
- Spec gaps the client needs: `FUN_02028630` (player marks), `FUN_02028B44` (player sprites), `FUN_0202724C`, `bg_a_spl`, the palette address low bit, remaining sound parameters.
