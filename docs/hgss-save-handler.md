# HGSS save handler: read-only milestone

This host-side adapter is deliberately separate from OpenWalker's device and
gameplay code. It reads a raw 512 KiB HeartGold or SoulSilver save exported from
a cartridge or emulator (not a save state or a container with extra footer
bytes). Python 3.10+ is sufficient. No ROM, network, installed PKHeX, external
library, or original graphics is needed. Supply the optional pack made by
OpenWalker Extractor 1.0 for the original sprite and route artwork.

## Try a real save without editing it

Close the emulator before copying its save. Work with a copy. In the repository
root, run:

```sh
python3 tools/hgss_save.py inspect /path/to/copy.sav
python3 tools/hgss_save.py preview /path/to/copy.sav \
  --box 1 --slot 3 --course 0 \
  --sprite-pack /path/to/OpenWalker-sprites \
  --out preview-session.json
./build/OpenWalker --session preview-session.json --profile preview-walk
```

On Windows use `py -3` instead of `python3`, and
`OpenWalker.exe --session preview-session.json --profile preview-walk`.
Choose a box, slot and unlocked course from the inspect output. Box/slot IDs
are one-based; course IDs are the original zero-based IDs. `--json` prints
structured inspector output locally. Omit `--sprite-pack` for built-in placeholder art, or
[generate the complete editable placeholder pack](session-format.md#sprite-pack).
Use `tools/sprite_pack.py import` to validate and install ZIPs or folders before
selecting one. The player-facing import picker will use the same host API.
`--seed` can make encounter selection repeatable in tests.

**Preview is not transfer.** This stage does not remove the Pokémon from its
PC box, reserve a native walker slot, alter rewards or author a return package.
Use a separate OpenWalker test profile, never replace an existing walk, and
do not treat preview rewards as earned in the source game. The output cannot
overwrite an existing file. No save file or extracted asset belongs in the
repository.

## Read boundary and data ownership

- A native HGSS flash save has two 256 KiB sectors. Each contains a general
  chunk (0xF628 bytes at sector start) and a storage chunk (0x12310 bytes at
  offset 0xF700). Rather than trusting a counter alone, validate each footer:
  native size, block index, known magic, CRC-16/CCITT-FALSE.
- The original game's `Save_GetSaveFilesStatus` and `Save_LoadDynamicRegion`
  select a coherent sector and load both chunks from that sector. PKHeX's
  generic Gen IV editor selects blocks independently; for a native HGSS
  walk, do not combine a trainer from one save transaction with boxes from
  another. This reader accepts a coherent older sector if the newer sector
  is damaged or incomplete and reports both copies; it refuses files with
  no valid coherent sector. Counter rollover is recognized.
- The general chunk holds the trainer name, native game and IDs, Pokéwalker
  native state, last course, steps, Watts and unlocked-course flags. The
  storage chunk contains 18 boxes of 30 encrypted 136-byte records with
  0x1000-byte box stride. Each selected record is decoded and separately
  checksum-validated, including encrypted empty records. Corrupt slots
  are explicitly reported rather than mistaken for valid Pokémon.
- The adapter preserves the exact raw bytes and decoded record in memory;
  the walk receives only necessary display and gameplay fields. Egg or
  empty slot, damage to the selected record, locked route or existing native
  outgoing companion blocks preview. Species type and experience curve
  metadata is host-only. All six curves match the Gen IV reference
  thresholds. Gen IV form-specific types are handled (Wormadam, Shaymin and
  Arceus using the held plate with Multitype); Rotom's original appliance forms remain Electric/Ghost.
- LCD labels support Latin ASCII and fullwidth Latin digits/letters. Other
  glyphs currently display as question marks, without changing the save.
  Full native multilingual names and all unmodeled fields will remain in
  the original boxed record, not be reconstructed from a preview.
- The course JSON is selected using native unlock flags. The adapter supplies
  the actual companion types for the favored-type discount and resolves
  the route's background ID through the extractor's separate
  `route-backgrounds.json`. The existing generic sprite importer performs
  species/form/gender matching and embeds only the selected sprites.
  The C++ core still does not read saves or know which game produced them.

## Follow-on milestones (not implemented)

1. Define a transport-neutral authenticated session/return envelope with unique
   transaction ID, originating save/trainer identity and return acknowledgement.
2. Make a **copy-only** native send operation first. Use the original complete
   encrypted Pokémon record, native outgoing slot and game-native semantics;
   never reconstruct it from LCD fields. Preserve the untouched input backup
   and reject already-outgoing Pokémon, wrong source, invalid checksums,
   stale or conflicting save, and existing destination path.
3. Return a copy with the *same* Pokémon identity and only legitimate earned
   deltas. Map captured Pokémon and items on the host; validate space and
   native data, handle duplicate/replayed results and interrupted writes,
   and apply the user's approved uncapped stroll experience rule. Verify
   every changed byte against the intended edits and required native metadata.
   Only acknowledge once the transaction and resulting save are durable.
4. Build a friendly box/course picker and separate platform transport adapters.
   Other games can implement their own adapter and companion progression
   without changing the portable walker.

## Source references

Layout, record and format behavior checked against primary implementation
references, without importing their code or original game art:

- [HGSS native save selection/CRC](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/save.c);
  [native Pokéwalker record](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/include/pokewalker.h);
  [native boxed Pokémon layout/shuffle](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/pokemon.c).
- [PKHeX HGSS block sizes and offsets](https://github.com/kwsch/PKHeX/blob/86d58edd5280da16f0bd7d2b9db105b36eadccb4/PKHeX.Core/Saves/SAV4HGSS.cs);
  [PK4 fields](https://github.com/kwsch/PKHeX/blob/86d58edd5280da16f0bd7d2b9db105b36eadccb4/PKHeX.Core/PKM/PK4.cs).
- `content/hgss/metadata/species.csv` contains only the factual national species
  ID, two Gen IV type IDs and experience-curve identifier, checked against the
  [personal metadata](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/files/poketool/personal/personal.json)
  and [experience thresholds](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/files/poketool/personal/growtbl.csv).

Generated fictional saves exercise both sectors, CRC corruption, mismatched
sectors, all 32 shuffle bit values, all six experience curves, encrypted
empty slots, eggs, exact source preservation, locked routes, sprite import
and CLI output. Linux CI additionally runs the exported session through
the real C++ SDL frontend. Testing on a real HGSS save copy remains required.
