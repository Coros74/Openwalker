# HGSS save handler

For the current experimental Android local send/return flow, see [Android local walk](#android-local-walk-experimental-device-test-milestone) below. Earlier copy-only CLI and read-only preview descriptions document the independent reference tools.

This host-side adapter is deliberately separate from OpenWalker's device and
gameplay code. It reads a raw 512 KiB HeartGold or SoulSilver save exported from
a cartridge or emulator (not a save state or a container with extra footer
bytes). Python 3.10+ is sufficient. No ROM, network, installed PKHeX, external
library, or original graphics is needed. Supply the optional pack made by
OpenWalker Extractor 1.0 for the original sprite and route artwork.

For the experimental Send / Receive / Recover workflow, see [copy-only desktop testing](hgss-copy-workflow.md). The original save is never overwritten.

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
selecting one. The Android read-only picker uses an equivalent portable C++ adapter, tested against this reference.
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

## Implementation roadmap

1. **Implemented as a fixture library:** define a transport-neutral authenticated session/return envelope with unique
   transaction ID, originating save/trainer identity and return acknowledgement.
2. **Implemented for generated fixtures:** make a **copy-only** native send operation first. Use the original complete
   encrypted Pokémon record, native outgoing slot and game-native semantics;
   never reconstruct it from LCD fields. Before a real native departure, show
   the backup/confirmation step and make a verified, durable backup of the
   original save; abort without edits if that backup cannot be made. Read-only
   browsing does not need a backup. Preserve the untouched input backup
   and reject already-outgoing Pokémon, wrong source, invalid checksums,
   stale or conflicting save, and existing destination path.
3. **Implemented for supported generated fixtures:** return the same
   Pokémon identity with original one-level-per-stroll XP (or opt-in uncapped XP up to level 100), friendship,
   ordinary bag and friend-gift items, native step and Watt progress,
   one eligible ordinary course unlock, and native stock HGSS captures
   with Pokédex registration in a single verified write. Interrupted
   commits and duplicate receipts are safe. Non-English capture generation,
   unsupported custom encounters and unverified native seeds are refused
   as an entire return, without consuming any earned reward.
4. **Copy-only desktop workflow:** send, receive, export, return, acknowledge and recover from separate host/walker directories. See [the testing guide](hgss-copy-workflow.md).
5. Android now has a read-only graphical box/course picker and optional-enhancement preview.
   A portable C++ host stage now produces native image copies for departure, recovery and return (including
   ordinary rewards and English stock captures), tested byte-for-byte against the Python reference.
   Wire device-local backup/receipt persistence, activation and publication before enabling writes;
   the current Android picker remains read-only.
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
the real C++ SDL frontend. A disposable English SoulSilver copy has since been verified in-game; native Android UI testing with a real copy remains required.

## Experimental transaction lifecycle (copy-only)

The first transport-independent **send/return** lifecycle is now implemented
as a library, regression fixture and explicit separate-output desktop CLI, not as a live save-editing command.
`hgss_save.py` still exposes only inspection and read-only visual preview.
Do not use the internal fixture adapter on an actual cartridge, flashcart or
personal emulator save in place. Use disposable copies as described above. Ordinary reward and supported captured Pokémon
writes are verified on generated fixtures only. Full native hardware
behavior, live transactions and device-to-device communication remain unverified/unfinished.
Android source selection and the box/course picker are read-only in this milestone.

### Boundaries

- `tools/save_handler/source.py`: a `SaveSource` reads a native immutable
  snapshot and conditionally commits a specific byte image. A snapshot is
  identified by SHA-256. A device-specific implementation must preserve a
  recovery copy and verify the committed bytes before signing its receipt.
  The experimental `CopySaveSource` exclusively creates a **separate**
  output file and refuses to overwrite or alias its input. Repeated commits
  with the exact same output are safe. It uses a temporary file, file flush,
  exclusive same-filesystem publication and directory flush on POSIX;
  unsupported filesystems fail closed. It is not a physical or remote adapter.
- `tools/save_handler/native_fixture.py`: pure native-image transformation.
  Departs by copying the exact encrypted PK4 to the native outgoing slot,
  selecting original course/box, and deleting the PC entry using the
  encrypted representation of an empty box record. It writes the changed
  general and storage chunks to the opposite sector with matching incremented
  counters and native CRCs, preserving the previous coherent sector and
  independent records. The touched PC box is marked modified for the game's
  incremental-save behavior. Checks the result using the native reader.
- `tools/save_handler/reward_fixture.py`: ordinary no-capture rewards, using
  the full original encrypted Pokémon record, the native growth curve,
  native bag pocket mapping and current HGSS progress. Capacity-check all
  changed pockets and the returning PC slot before staging a replacement.
  The original save, previous coherent sector and unrelated fields remain
  unchanged.
- `tools/save_handler/capture_fixture.py`: generate supported original stock
  HGSS caught records and register the native Pokédex. Independent PKHeX
  legality oracle accepts all 162 fictional original encounter records
  as Pokéwalker encounters; verification only, not an application dependency.
- `tools/save_handler/transfer.py`: host-owned journal and explicit phases
  **departing → walking → returning → complete**. Persist staged bytes and
  private transaction data before allowing a save commit. Journal writes
  are atomic and guarded by an exclusive lock; restart loads the same
  phase. A crash after commit but before acknowledgment can retry the same
  pending image and get the same receipt from the copy adapter. An orphan
  lock requires deliberate recovery, not automatically deleting a possible
  live writer's lock. Store the private journal outside version control;
  it contains the original PK4, transaction key and pending save image.
- `core/include/pwx/session.hpp`: optional versioned opaque transfer
  binding; the pure C++ core exports a settled result from a checkpoint
  with the matching session fingerprint. It contains no HGSS-specific
  data, file I/O, secret key or transport. A preview/demo cannot export a
  bound return result. The application frontend must eventually handle
  import/activation, checkpoint persistence, authenticated communication,
  receipt verification and clearing a confirmed returned walk.

### Message contract v1

On confirmed departure, the activation contains the usual schema-1 walker
session plus `transfer: {"schema":1,"walk_id":"<32 lowercase hex>",
"departure_sha256":"<64 lowercase hex>"}`. The host releases the session to
an adapter only after verifying its receipt. The private, random 256-bit
session key is **separate** from the gameplay JSON. An actual future
transport must establish and protect that key using an authenticated
confidential connection; merely knowing the walk ID is not authentication.
The core does not manage keys or devices.

A settled C++ result has this shape (the IDs here are illustrative):

```json
{
  "schema": 1,
  "kind": "walk_result",
  "walk_id": "0123456789abcdef0123456789abcdef",
  "departure_sha256": "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
  "total_steps": 40,
  "watts": 2,
  "items": [],
  "captures": [],
  "friend_gifts": []
}
```

The v1 result describes a fresh single-stroll profile. The adapter must not
start that profile with unrelated old/demo steps or balancing data; if
lifetime statistics are carried across strolls in a future frontend, track
the departure baseline separately. Watts here are the remaining earned
balance, not the HGSS save's previous cumulative total. Captures are **indices
0–2** into the immutable selected session encounters, not arbitrary Pokémon
records supplied by the sender. Items and friend gifts must belong to the
retained route; capacity bounds are checked. The return logic, not the result, derives XP/friendship and native captured data.
New walks default to the original one-level-per-stroll reward. The optional
uncapped walking XP enhancement lifts that per-walk limit but still caps
at level 100. See [enhancement choices](walk-enhancements.md). Neither mode
changes the companion's moves or species; the native stroll return does neither.

A native durable save receipt uses `schema:1`, `kind:"save_receipt"`,
`operation:"departure" | "return"`, the same walk ID, and the exact
`before_sha256` / `after_sha256` image hashes. The host contract wraps
both receipts and results in `{"payload":{...},"hmac_sha256":"..."}`.
HMAC-SHA256 covers the UTF-8 canonical JSON payload (sorted keys, no
extra spaces, ASCII escaping), using the private 32-byte session key.
The generated fixture uses Python's standard-library HMAC as a test
implementation. C++ emits the unsigned canonical data fields; the outer
authenticated transport adapter must wrap/verify them in a real deployment.
The receipt is meaningful only when the trusted source adapter actually
read back the durably stored bytes. HMAC binds the transaction, not the
truthfulness of a compromised endpoint or resistance to cheating.

### Return safety and current limits

The return independently reads the current save, checks raw stable trainer
identity (including game and IDs), native counter not older than departure,
native outgoing state, course/original box and exact encrypted PK4; refuses
a matching PID/species/OT identity already present in PC storage. It does
**not** require the entire current save to match the old outgoing hash;
gameplay may have continued. It uses the original slot if empty, otherwise
finds a free PC slot; refuses a full PC or corrupt records. The fixture
return preserves the original identity and every decoded PK4 field except
experience, friendship and checksum; the encrypted record is re-shuffled
and re-encrypted with the new checksum. It clears the native outgoing slot.
Ordinary rewards are indivisible: if a bag stack/pocket or the PC is full,
the result stays active, no image is staged, and the player can retry after
freeing space in their current save. Supported captured Pokémon occupy
separate reserved PC slots and update native seen/caught/gender/form/language
records. Every affected box is marked dirty. Unsupported captures (including
a non-English game or missing valid native time-of-day seed) cause **the
entire result** to be refused, including its ordinary rewards. Special
lifetime-step reward delivery, move/evolution handling, additional language
capture names and physical pairing-metadata writes remain deferred.
The original handheld's complete IR pairing/receipt behavior is not
emulated here.
The full receipt lifecycle requires durable sender and receiver records;
restoring old game saves or duplicating host journals manually is not
protected by this single-journal prototype.

Tests generate fictional native saves, preserve exact source bytes, prove
that the original PC entry exists in one native location only, exercise
both native sectors, lost outbound and return receipts, recovery on restart,
idempotent retries, stale counter, wrong trainer, wrong PK4, invalid signed
result, full PC, occupied original slot and intervening save edits. Linux
CI emits the actual C++ return result from the exact activation produced
by the Python host, then authenticates and returns it with the copy-only
adapter. A second nonzero C++ result uses real walker step/Watts counters
and stock route items, proves earned reward writes, intervening bag/money
updates, and lost acknowledgment/replay safety. Tests verify all 32 PK4
shuffle values round-trip exactly, capped stacks and counters, full bag
and retry, sorted pockets, friendship bonuses, multiple-level XP and
National Dex route gates. A third real C++ result exercises three captured
Pokémon and rewards together, multiple PC boxes, native caught/seen/language
marks and replay-safe write-back. This is **not** a claim of successful live
HGSS reward transfer.

### Native ordinary reward rules

- Add one XP per accepted stroll step. Unlike the original one-level cap,
  this project intentionally allows multiple levels, limited by the
  companion's level-100 growth threshold. On each gained level apply the
  original level-up friendship tiers (5/3/2, thresholds 100/200), luxury
  ball and matching egg-location bonuses and Soothe Bell multiplier.
  Use the original overlay's location 8, and add one unmultiplied point
  once per stroll of at least 5000 steps, including level-100 Pokémon.
  Limit friendship to 255. No other PK4 fields or moves are re-created.
- Native stock item mapping is the factual item ID, field pocket and stock
  walker reward membership in `content/hgss/metadata/items.csv`. The 513
  nonzero mapped IDs come from the pinned item constants and
  `item_data.csv`; 156 reward IDs are the union of the 27 canonical routes'
  ordinary item tables. Grant only route-bound, verified stock rewards;
  ordinary and friend gifts share bag stacks. Each pocket is a sequence
  of 4-byte item-ID/quantity pairs. Ordinary stacks cap at 999, TM stacks
  at 99, key items/HMs at one. Berries and TM/HM pockets sort by numeric ID;
  other pockets preserve slot order. Invalid/duplicate occupied stacks in
  any affected pocket fail closed.
- Add session steps to the current saved lifetime total and remaining Watts
  to current native cumulative Watts, each capped at 9,999,999. The original
  device transmits a lifetime total; this fresh-session host translates
  per-stroll steps to lifetime progress. Verify the native Pokédex magic
  and read its actual National Dex flag (rather than the duplicated trainer
  flag). Unlock at most one eligible locked ordinary course per return
  in native ID order (0–7 before National Dex, 0–19 afterward); never
  grant external event routes from Watts.

Reward behavior references:
[native friendship level-up modifiers](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/pokemon.c),
[native bag and sort behavior](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/bag.c),
[item pocket metadata](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/files/itemtool/itemdata/item_data.csv),
[HGSS bag native offsets](https://github.com/kwsch/PKHeX/blob/86d58edd5280da16f0bd7d2b9db105b36eadccb4/PKHeX.Core/Items/Bags/PlayerBag4HGSS.cs),
[native Pokédex struct](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/include/pokedex.h).


Native mutation references:
[PC storage and empty-slot handling](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/pokemon_storage_system.c),
[Pokéwalker native record functions](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/pokewalker.c),
[native outgoing overlay](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/asm/overlay_112.s),
[save sector and incremental PC writes](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/save.c).


### Native capture generation (English HGSS fixture only)

For a new native walk, retain the actual original-format time-of-day seed
(0–86399 seconds since midnight) in the private host journal. Generic preview
and older native fixtures with other/absent seeds remain readable and can
return ordinary rewards, but may not generate captures. Verify the three
host-selected encounter records against that seed and stock HGSS route.
After the three selection RNG advancements, use two successive 15-bit
Gen IV LCRNG draws per registered caught Pokémon to assign all six IVs.
Choose a stable, keyed host nature draw from the original 24 permitted
natures (not Quirky), and derive a nonshiny PID from trainer ID and gender
ratio, matching the native personality conversion. Invalid boundary cases
choose another valid nature without changing captured species or IVs.
Ability comes from native PID parity and recorded species abilities.
Avoid collisions with the outgoing identity or an exact duplicate boxed
record; two legitimate records with identical species/OT/PID but distinct
IVs are otherwise permitted.

The exact encounter species, level, moves, held item and form are host-selected.
All 162 source records were cross-checked against PKHeX's native encounter
table; genderless Staryu is normalized from the overlay's raw zero to
actual genderless. The generated PK4 carries the actual trainer name and
IDs, gender, game, English language, encoded uppercase nonnicknamed species
name, native base friendship, level XP, current host capture date, Poké Ball,
met level and Pokéwalker location 233 (extended field, with Faraway Place
3002 in the DP field). PP comes from Gen IV move data. Preserve the rare
fourth-slot residual PP of 20 for the native Pikachu/Geodude encounters
that overwrite their fourth level-up move with an empty move. Actual
met date/time will use the receiving device when physical adapters exist.

Every catch gets a reserved free PC slot before any commit. Register native
seen/caught bits, first/second seen gender and the English caught-language
bit without overwriting prior discoveries. The sole special form index
among the stock routes, base-form Shellos, updates its native two-bit
form-order byte while retaining an existing opposite form. No other species
or forms are invented. The private journal stages exact capture bytes,
return position(s) and the complete resulting save image before delivery;
retry after a lost receipt cannot generate new PIDs or duplicate rewards.

The capture metadata tables contain factual species gender thresholds,
abilities, base friendship, English names, and move PP for the 118 species
and 213 moves in the stock routes. Checked against pret native personal data,
ability constants and move table, plus PKHeX English names, MoveInfo4 and
all 162 stock Pokéwalker encounter records. No third-party code or game art
is linked into OpenWalker. Linux CI runs an independently fetched pinned
PKHeX legality oracle as a **test only**, using 162 fictional PK4 records
covering every slot of all 27 courses. PKHeX accepted all 162 as native
Pokéwalker encounters. This oracle cannot establish live cartridge or
emulator save compatibility; controlled real-save-copy testing is still
required.

Capture references:
[native Pokémon creation and personality conversion](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/pokemon.c),
[Gen IV native trainer memo](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/trainer_memo.c),
[native Pokédex registration](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/src/pokedex.c),
[PKHeX Pokéwalker RNG oracle](https://github.com/kwsch/PKHeX/blob/86d58edd5280da16f0bd7d2b9db105b36eadccb4/PKHeX.Core/Legality/RNG/ClassicEra/Gen4/PokewalkerRNG.cs),
[PKHeX native encounter verifier](https://github.com/kwsch/PKHeX/blob/86d58edd5280da16f0bd7d2b9db105b36eadccb4/PKHeX.Core/Legality/Encounters/Templates/Gen4/EncounterStatic4Pokewalker.cs),
[Gen IV PP table](https://github.com/kwsch/PKHeX/blob/86d58edd5280da16f0bd7d2b9db105b36eadccb4/PKHeX.Core/Moves/MoveInfo4.cs).

## Android local walk (experimental device test milestone)

Android now exposes a real local send and return behind the existing picker.
For the first tests use a **disposable copy** of an English raw 512 KiB HGSS
save, and close the game/emulator before both transfers. Other languages,
cartridges, flashcards and wireless are not yet enabled in this frontend.

1. Select the writable local document, PC Pokémon, course and optional rules.
2. Choose **Go for a stroll**. OpenWalker automatically creates a dated, separate
   app-private backup and verifies it against the source byte-for-byte, before
   any native mutation. The **Save backups** screen exports verified copies on
   demand; private backups are removed if the app is uninstalled. A distinct
   before-return backup is made as well. Future native desktop hosts should
   use a `backup` folder beside the app (subject to writable installation
   path); native 3DS hosts should use `sdmc:/3ds/Openwalker/backup`.
3. The host creates a private durable transaction with the exact original and
   staged images, binding, immutable session and random key. It requires a
   persistable writable local file (Android external storage/downloads provider;
   regular seekable file), not a cloud document, pipe, savestate, or read-only
   URI. It writes only the inactive sector's general and storage chunks, with
   their footers last, flushes them, then reopens and verifies the full image.
   Only after this success is the separate real walk profile activated.
4. Start walking and use the LCD normally. Reopening resumes the bound walk;
   the previous demo profile is kept separate and not exposed as a walk.
5. To return, close the game, select **Connect → Return Pokémon → Local Save**,
   and choose the current writable local save again. It may have moved, but
   must contain the post-departure outgoing record. Hardware step sampling
   pauses while reviewing. The host verifies the raw trainer identity and
   exact native outgoing PK4, counter, room for companion and every catch,
   valid item stacks, and stock reward limits, without writing the save.
   Review the actual staged level gains, Watts and rewards, and choose
   **Keep walking** to cancel (the original session remains active).
   Confirm **Transfer back** to revalidate the selected file byte-for-byte,
   back it up, durably journal the selected destination and publish the native
   image. The host verifies the entire image before clearing the active walk
   marker and displaying success. No reward is applied partly.
6. An interrupted departure/return opens a resumable transaction screen. Pending
   data and verified backups are retained. An exact already-written image is
   treated as a completed commit. If interrupted, only bytes from the recorded
   before/after images can be resumed; unrelated external edits block resumption.
   Do not reopen or modify the save during a pending transfer. An unsupported
   provider or damaged/changed save fails closed; consult the untouched backup.

The core receives the selected companion and route, optional pinned user art,
and a transfer binding. No whole save leaves the device. Android-specific
file publication was confirmed on a physical Android device; the new return-review workflow and interruption handling still need physical-device validation;
the native image transformations are covered by fictional differential tests,
including all 162 stock capture variants and the independent Python/PKHeX
oracle. The older Python copy-only CLI remains available for desktop testing.

## Native SD host and portable backup/publication groundwork

The native host-capable 3DS build now opens a read-only game-save manager
from the walker (Y on the bottom-screen prototype controls; the final
Connect-menu integration is separate). It navigates `sdmc:/` without
assuming TWiLight Menu++'s ROM directory, displays only folders and
case-insensitive .sav files, reads a raw 512 KiB image, validates it with
the existing HGSS preview, and lists PC box entries and unlocked courses.
It never writes or backs up a save simply because a user browses it.
See [SD save preview](../platforms/3ds/SD-SAVES.md).

The optional host file library `host/common/save_file.cpp` is separate
from the core and socket adapter. It reads an exact regular raw image in
bounded chunks, refusing incomplete or incorrectly sized files. Before a
future actual departure or return, call `createVerifiedHgssBackup` with
the original path and an immutable previously validated 512 KiB snapshot.
It rereads and compares byte-for-byte, reserves a unique dated backup
subdirectory via exclusive mkdir, writes `original.sav` using exclusive
creation and flushes and closes it, reopens and compares every byte,
then rereads the original again. Only after this succeeds does it flush
a completion marker `verified.txt` including the original path and return
the completed backup path. Existing backups and the original file are
never overwritten. Partial directories without the marker are not
completed backups. No rename-over-existing or hard-link is needed on
FAT32. On native 3DS the platform's fsync routes to libctru's
[FSFILE_Flush](https://github.com/devkitPro/libctru/blob/master/libctru/source/archive_dev.c);
actual hardware behavior still needs testing. The intended 3DS backup
root is `sdmc:/3ds/OpenWalker/backup`.

The pure `makeHgssWritePlan` port of Android's LocalImagePlan checks that
a staged image changes exactly one sector and only its general/storage
chunks. It returns the two chunk bodies followed by their two 16-byte
footers, so the previously coherent sector is preserved during an
interruption. `compatibleHgssPartialWrite` detects unrelated changes in
a staged restart; it is not permission to overwrite a source. Call these
only on an image produced by the validated host stage functions. The
platform still has to persist and verify a journal tied to the authenticated
walk, re-read before writing, flush and read back the completed save, and
return a durable receipt. These foundations deliberately provide **no
file-write/commit function**. Until that transaction and physical hardware
validation exist, no native game save is modified.

The portable test exercises failures (wrong lengths, stale preview,
duplicate timestamp, invalid backup target, unrelated partial edit) and
an independently generated real HGSS-shaped fixture. Publication is
simulated in memory: the old coherent sector remains selected until both
new footers are applied, then the native departure and recovery match the
exact staged images. The fixture is byte-for-byte untouched after backup.

### Native durable SD/file transaction foundation

The host-only `pwx/host/save_transaction.hpp` now exposes preparation and
publication of locally staged native HGSS transactions. The caller chooses a
unique 32–64 lowercase hex transaction ID and a local save path. It must
authenticate the walk, lock concurrent operations, close the game, and obtain
the appropriate confirmation. Preparation reruns the native departure, return
or recovery recipe on the exact previewed image, creates a separate verified
dated backup, and reserves an exclusive journal directory. It writes and
flushes immutable before/after snapshots and a versioned recipe with the
source, journal and backup paths and transaction ID. A matching ready record
is required; a failed/incomplete preparation does not modify the save.

Publication reconstructs the result with the original native recipe and
validates both snapshots, the independent backup and marker, and the
transaction identity. It opens only an existing, regular, exact-length raw
save without truncation or creation. It rereads that descriptor, requires
the exact original unless a matching durable commit intent exists, then
writes only the inactive general and storage bodies, flushes them, writes the
two footers, flushes and verifies the full image on the descriptor and by
reopening the path. A separate verified completion record makes retries
idempotent. Torn intent/completion records are never taken as valid and
exclusive bounded numbered retries never overwrite them. A completed
transaction never reapplies a write, even if the game has advanced.

Recovery is conditional: only an existing matching journal authorizes a
resume, and every source byte must match either its before or after value.
Unrelated edits, missing/damaged snapshots or backups, and different
transaction IDs or paths fail closed. **Pending after commit intent is not
a cancellation**: finish or recover the same transaction before a new walk.
Local journal files are private trusted host state, not network messages or
cryptographic authentication; the transport must separately authenticate
session/receipt data. POSIX desktop directories are flushed as well as file
contents; native FAT32 and Windows use file flush/readback and exclusive
creation, not rename-overwrite/hardlinks. This does not guarantee protection
against arbitrary SD/controller failure, concurrent game writes or malicious
local filesystem modification. The original independent backup is retained.

Synthetic fixture tests deliberately interrupt every body chunk, flush,
footer, and completed-write-before-receipt boundary, exercise a torn footer
and receipt, reject conflicts and malformed preparation, and validate native
departure, recovery and rewarded return. Physical SD card behavior still
requires a hardware test. No write action is exposed in the 3DS preview
interface yet; real remote transfer and its explicit host confirmation will
be integrated separately.
