# Eight players

A feasibility note, nothing built (2027-01-01). For the Wii port (USA `G4SE01`). Any of this would be a separate, optional
mode; the normal game stays as it is.

**In short:** eight people sharing four Links is realistic. Eight Links is a research project.

## Why eight Links is hard

- `PlayerManager_804A6F28` holds `mPlayers[4]`, and its other per-player tables have four entries too.
- The source has about 1,400 loops that count to four, in 251 of the 528 game files. Not all are about players; each needs
  a look. About 240 files ask for a player by number.
- Some values have room for four only, such as two bits for each player in one byte (`GameRoot` `field_0x83`). Past that,
  other data is overwritten, possibly saves.
- The GBA link (`lbl_804DB798`, the upload queues, the update sizes) is four of everything.
- Formations, puzzles for four, "Gather the four", the corner panels and the colours assume four Links. The stages would
  need redesigning.

## Radio, speed, memory

- DSes are numbered 1-15 on the radio, so eight should fit. Our code stops at four (`DS_MAX` in `src/wii/ds_host.c` and
  `src/wii/ds_gba.c`).
- Each DS adds data and a reply slot. Estimate: 2 or 3 sends a frame instead of 4. Do the changes in
  `DS_LINK_PROTOCOL_IDEAS.md` first.
- Not measured: the Wii's speed and memory with more Links, sprites and GBA screens.

## Options

| Option | Feasibility |
|---|---|
| Eight people, four Links: two share one and swap on a button, at a new stage or after a game over | realistic; nearly all in our DS code |
| Eight Links in Shadow Battle only | hard; no story puzzles, but the same four-player code |
| Eight Links in the main game | a huge job, and the stages are still made for four |

## Where to start

1. DS lag first; more DSes make it worse.
2. Shared Links. The one waiting sees the partner's screen and can take over at once. It also tests eight DSes on the
   radio, which eight Links would need anyway.
3. Only then, if still wanted: a fifth Link walking in one empty room, to see how much breaks.

To decide for 2: when a swap is allowed, who may ask for it, and what happens when one of the two loses the link.
