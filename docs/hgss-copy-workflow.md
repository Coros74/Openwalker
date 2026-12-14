# Experimental HGSS desktop Send / Receive / Recover

**Use disposable copies only.** Generated fictional save files pass the
native round-trip tests, including capture rewards and interrupted writes.
One disposable English SoulSilver returned copy was loaded successfully in the
game; its companion gained a level and three catches were identified as
Pokéwalker-origin. This does not establish live cartridge/SD access, other
regions or all reward paths. Do not use a production save as input or replace
one with the output. Back up the
original outside the test directory. Close the emulator when copying files.
Use raw 512 KiB HGSS saves (not save states). Use English HGSS for captures.

This is a local file exchange prototype, not a release or automatic
Wi-Fi/IR/Bluetooth connection. The host owns the actual native save and
the durable journal. The walker owns its separate game profile. For any
device pairing, only the confidential activation package, result and receipt
need to travel. No whole save, boxed raw Pokémon record, private journal,
or native trainer IDs need to leave the host. Future native device adapters
can replace the file exchange without changing the game or host rules.

## Setup

Use the source checkout corresponding to the test build and Python 3.10+.
From the repository root, create separate `host` and `exchange` directories
and put **a disposable copy** at `host/original.sav`. The walker directory
will be created automatically. Replace box/slot/course below with the
actual values printed by Inspect. The commands use Linux paths and
`python3`; on Windows use `py -3` and set `--app` to the matching
`OpenWalker.exe` path (keep its DLLs beside it). Use an ordinary local
filesystem supporting atomic hard links (NTFS/ext4, not FAT/exFAT).
Do not share the confidential activation or journal publicly.

```sh
python3 tools/hgss_save.py inspect host/original.sav
```

### 1. Send from the host

List optional rules before departure with `python3 tools/hgss_transfer.py enhancements`.
New walks default to authentic XP (at most one level). To enable uncapped
walking experience, add `--enhancement uncapped-walking-xp` to the Send
command. Optionally use `--enhancement walking-friendship` for the native
field-style walking friendship rate or `--enhancement no-sleep` for an always-active virtual LCD. The host locks the chosen rules in the private journal before
departure; the walker result cannot change them. See [enhancement options](walk-enhancements.md).

```sh
python3 tools/hgss_transfer.py send host/original.sav --box 1 --slot 3 --course 0 --journal host/walk.json --out host/departed.sav --activation exchange/activation.json
```

Add `--sprite-pack /path/to/extracted-pack.zip` (or a loose pack folder) if desired. A native departure
copy is written to `host/departed.sav`. Verify it independently if desired;
the original remains unchanged. The host saves the original native outgoing
record, immutable selected encounters, session key, staged writes and
receipt in the private journal. Never copy this journal to the walker.

If interrupted, use the exact same source, journal, output and activation
paths with `resume-send` instead of `send` (omit selection arguments).
It will finish the same staged write; it won't choose another Pokémon or
replace a different file. If a crash leaves `.lock`, verify the process
is stopped before removing only that stale lock. Retain the journal and
every original/current/returned copy.

### 2. Receive and play on the walker

Transfer only `exchange/activation.json` securely to the walker. It contains
the selected Pokémon, route, sprite art, trainer display name, opaque walk
binding and a confidential per-walk pairing key.

```sh
python3 tools/hgss_transfer.py receive exchange/activation.json --walker-dir walk-device --app ./build/OpenWalker
./build/OpenWalker --profile walk-device/walker
```

On Windows launch `OpenWalker.exe --profile walk-device/walker` instead.
This is a fresh, zero-step walk (no demo starting Watts). The profile and
session are retained between runs, so always use the same profile on resume.
Use Left/Enter/Right; the desktop `S` key simulates 20 steps for testing.
Complete any minigame before exiting with Escape, then export the settled
profile. Never run two processes against the same profile. A left-over
`walker.desktop-lock` directory may be removed only after verifying that
the old process is no longer running.

### 3. Return to the host

```sh
python3 tools/hgss_transfer.py export --walker-dir walk-device --app ./build/OpenWalker --out exchange/result.json
python3 tools/hgss_transfer.py return host/departed.sav --journal host/walk.json --result exchange/result.json --out host/returned.sav --receipt exchange/receipt.json
```

Export seals the actual desktop checkpoint, preventing further gameplay
with that profile; keep it until host acknowledgement. Repeating an export
returns the same signed result, not a newly generated one. The host uses
a **current** copy of the originated save. If you have made later changes
on an isolated emulator test save derived from `departed.sav`, close the
emulator and substitute a fresh export of that test save for
`host/departed.sav`. The host verifies trainer, original native outgoing
record, course, save counter, reward legality and capacity, and writes a
separate returned copy without altering either input. Pending results stay
active when a capacity/identity check fails. Once a valid return is staged,
retry the same current input and output; changed data is not overwritten.

Open only the returned **disposable** copy in the test emulator; inspect
the original companion, any caught Pokémon, earned items and Watts.
Send only the authenticated receipt back to the walker:

```sh
python3 tools/hgss_transfer.py ack exchange/receipt.json --walker-dir walk-device
```

The walker retains the closed profile and acknowledgment. Start every new
walk with a new journal and separate walker directory. No automatic deletion.

### 4. Recover a lost walker (alternative to Return)

If the walker is lost, reset or uninstalled, use the host's original
journal and **current** outgoing save copy. This forfeits the unreturned
walk's steps, Watts, items, caught Pokémon and other rewards. It restores
the exact original boxed Pokémon, without awarding XP or unlocking routes.

```sh
python3 tools/hgss_transfer.py recover host/departed.sav --journal host/walk.json --out host/recovered.sav --receipt exchange/recovery-receipt.json --forfeit-rewards
```

Capacity and trainer checks still apply. A failed check preserves the
active walk. The journal permanently closes the recovered session; a
later result from the old walker will be rejected. If a return was already
staged, finish/retry that transaction instead of switching to recovery.
If a recovered walker device turns up, acknowledge the recovery receipt
with `ack`, which closes that local profile without deleting it.

## Scope and verification

Generated-fixture coverage includes separate host/walker directories,
real C++ profile creation and settled export, three native captures and
ordinary rewards, repeat receipt, no source modification, wrong trainer,
full PC, explicitly confirmed reward forfeiture, interrupted departure and
recovery, and stale result rejection. The test-only helper inserts known
earned counters/inventory into a native C++ checkpoint; ordinary players
play the actual app. All 162 stock encounters have independently passed
the PKHeX legality oracle. Real save testing remains a separate milestone.
Copy-only transaction IDs do not provide online anti-cheat or prevent
someone deliberately restoring old saves/journals. A future authenticated,
confidential network adapter must deliver activation keys securely, and a
UI must require intentional recovery confirmation. No live cartridge,
emulator or network writes are implemented by this command.
