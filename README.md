# OpenWalker
An independent, open-source reimplementation of the Pokéwalker experience, designed to work across devices and connection methods. Not affiliated with Nintendo, Game Freak or The Pokémon Company.

## Host save handler (HGSS preview)

The separate host-side reader validates a local raw HGSS save, lists PC-box Pokémon
and unlocked courses, and creates a test session using your selected Pokémon and
the [OpenWalker Extractor](https://github.com/Coros74/Openwalker-Extractor/releases/latest)
sprite pack or a [custom/placeholder pack](docs/session-format.md#sprite-pack).
The [complete original placeholder template](https://github.com/Coros74/Openwalker/releases/tag/sprite-pack-template-v1) matches the built-in artwork and can also be generated using
`python3 tools/generate_placeholder_pack.py --out placeholder-sprite-pack`;
validate and import external assets from a single Extractor ZIP with `tools/asset_pack.py`, or use `tools/sprite_pack.py` for only sprite art. The host tools run offline with Python 3.10+ on Windows and Linux. It **never modifies
the source save** at this stage. See [save handler usage and safety design](docs/hgss-save-handler.md).

On Android, the app opens the save and transfer hub when no linked walk is
active. Choose a local save or prepare a send-to-device preview. An activated
walk resumes directly in the walker; **Connect** handles trainer exchange and
choosing a return destination. The temporary **Open demo walker** option keeps
standalone testing available without modifying a save. Browse all 18 PC boxes, select an
eligible Pokémon and unlocked course, and review the optional enhancements.
The native C++ preview adapter is independent of the walker engine and
agrees with the existing Python reference. Import a sprite pack to see
the original box icons and route art, and optionally hear its menu track after a save loads.
This milestone is strictly read-only: no Pokémon is removed, no walk is
activated, and no wireless transfer or live save write occurs.

## Single-file asset packs

The Extractor defaults to a portable ZIP. On Android, choose **Settings (⚙) →
Import OpenWalker asset pack (ZIP)** and select that file directly. The app
detects the included sprite pack, interface icons, sound effects and optional
menu track. Missing components leave previously imported components alone.
The demo's companion and all three current route encounter species (including
battle and caught-Pokémon inventory art), the route background, interface and
sound updates appear immediately. Previously imported ZIPs are remapped automatically on app
startup. The full sprite pack and music also support the Android graphical save preview.
For a partial custom pack, ZIP just the desired components. Previously installed
loose-file artwork and sound settings continue to load. No ROM or save is imported by this operation.

For desktop host tools or preparing files for the SD card on 3DS, use:

```sh
python3 tools/asset_pack.py import /path/to/pack.zip --out my-assets
```

See [asset pack details](docs/session-format.md#single-file-asset-bundles).
The desktop and 3DS walker frontends currently use their existing local theme
and sound paths, and the host can select art directly from a ZIP when creating
a session. No graphical 3DS ZIP picker is included yet.

## Walker game core

The 96×64 virtual LCD draws an animated 64×48 Pokémon placeholder (two frames), a separate 32×24 route sprite, status marks and a step counter. The menu is navigated with just three logical buttons. Every sprite is a replaceable, indexed-pixel view; the included demo artwork is original placeholder art, not extracted game assets.

- **Left / Right**: navigate menus (from home, enter at Settings / Poké Radar)
- **Enter, Space or A**: confirm (from home, opens the menu at Connect)
- Desktop gamepad: D-pad or left joystick, A
- Desktop mouse: click one of the three onscreen buttons
- **S**: simulate 20 steps in the desktop demo; not a game control
- **Esc**: exit the desktop window
- **Hold Enter, Space, A or the middle onscreen button** for half a second to wake the sleeping LCD

The demo starts with an illustrative 367-step count, increments watts at one per 20 steps, and follows the original six-item menu navigation. Trainer Card shows local time and seven days of history; step and watt caps and day/hour rollover follow the original rules. Dowsing is playable: six grass patches, two chances, a near/far hint, 3 W per use, and three item slots with replacement on the fourth find. All 27 original courses are canonical JSON route files, supplying the real item thresholds and odds. Poké Radar is playable for 10 W: search four grass patches, then attack, evade or catch a wild Pokémon. Each course includes its six original encounter records, three selected per walk, step thresholds and favored-type step bonus. The battle uses four HP, response probabilities, three catch checks, and a separate three-Pokémon capture inventory. Settings now supports volume (off/low/high) and ten contrast levels, with a virtual LCD that blanks when idle and wakes by holding Confirm for half a second. Trainer-to-trainer peer exchanges, separate friend gifts, and recent trainer history are implemented in the portable core. Connect offers trainer exchange or returning the Pokémon, with a choice of local save or another device for returns. Android and 3DS support local or wireless stroll transfers. The desktop Save Manager can host a stroll over Wi-Fi. The ordinary inventory skips empty slots, with a separate ten-slot friend bag. Battery-equipped platforms can display a blinking low-battery indicator. Special event distributions are deferred to host/link integration. Local walker session persistence and native 3DS pedometer sampling are implemented. The ordinary walker game core is implemented and tested; the read-only HGSS save adapter and Android frontend are available; a copy-only transactional send/return library covers ordinary earned rewards (XP, friendship, Watts, items and route unlocks) and stock English HGSS captures with Pokédex registration. A test-only PKHeX oracle verifies all 162 generated original encounter slots. A disposable English SoulSilver return copy was also checked in the game, including a companion level increase and three Pokéwalker-origin captures. Wear OS and additional game generations remain future work. See [peer exchange contract](docs/peer-exchange.md) for adapter integration. The walker accepts a self-contained session with route rules, companion/trainer data, selected encounter records and optionally supplied sprite data.

### Desktop (Windows/Linux)

A C++17 compiler, CMake 3.16+, and SDL2 development headers/libraries (2.0.18+).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/OpenWalker
```

For actual HGSS saves, build with the secure transport enabled and open **Game Saves** (F1, controller Start, or `--save-manager`). See the [desktop walkthrough](docs/desktop-host.md) for setup, verified backups, Wi-Fi sends and returns.

For standalone testing, the desktop demo accepts any original course ID (including special courses) and an optional starting step count, without modifying a game save.

```sh
./build/OpenWalker --list-courses
./build/OpenWalker --course 22 --steps 10000   # Yellow Forest
```

On Windows, the executable is `OpenWalker.exe` (may be under `build/Release/` with the Visual Studio generator). GitHub Actions provides a portable Windows prototype with the required DLLs.

### Native Nintendo 3DS homebrew

Install devkitPro's 3DS toolchain (`3ds-dev`), set `DEVKITPRO`, and run:

```sh
make -C platforms/3ds
```

Copy `platforms/3ds/OpenWalker.3dsx` to the SD card and launch with the Homebrew Launcher. GitHub Actions also builds an installable `OpenWalker.cia` for a custom-firmware 3DS. Both share the same local walker profile; installation is not a second walk. The Home Menu icon/banner and short chime are original generated artwork.

To package and verify both formats locally on Linux x86-64:

```sh
bash tools/fetch_3ds_packaging.sh "$PWD/platforms/3ds/build-tools"
make -C platforms/3ds verify-packages \
  MAKEROM="$PWD/platforms/3ds/build-tools/makerom" \
  BANNERTOOL="$PWD/platforms/3ds/build-tools/bannertool" \
  CTRTOOL="$PWD/platforms/3ds/build-tools/ctrtool"
```

The pinned upstream downloads are hash-checked. CI validates the CIA title ID,
content hashes, executable/icon/banner and embedded 3DSX SMDH. No retail ROM,
game keys or official sprites are required. The unsigned homebrew package
requires suitable custom firmware; installation and launch on real hardware
still need testing. Use only the intended `000400000F47A100` homebrew title
ID (and check for existing title-ID collisions before installing).
 Left/Right or the Circle Pad moves the upper walker, and A confirms (hold A to wake an idle display). Up/Down moves the lower menu highlight; Y or a tap opens an entry. START exits. The top screen renders the same virtual LCD at integer scale. The 3DS reads the system pedometer, starting at zero credited steps on its first launch, and retains its baseline across restarts. Physical hardware testing is still needed. Open **Walker Case** in the lower menu to preview and choose the Poké Ball, Great Ball, Ultra Ball, or Master Ball case. Tap a skin or use the D-pad to preview it. Tap Apply (or press **A**) to remember it, or Cancel (or **B**) to leave it unchanged; only the shell changes, not the LCD.

For game saves, choose **Send to Walker** to select your Pokémon and route, then choose **Local (this device)**, **Wi-Fi** or **Local wireless (3DS)**. An unfinished wireless departure can be resumed from the same Send to Walker entry, or safely restarted if the original save and unused draft are verified. Choose **Receive Walk Results** to bring a remote stroll back to its game save. Use **Transfer Recovery** for other interrupted operations. To receive Pokémon or finish a local stroll, use **Connect** in the upper walker screen.


### Local walker data

Normal desktop launches retain the walker session in SDL's per-user application data folder (the files are named `walker.a` and `walker.b`). The 3DS stores the pair in `sdmc:/3ds/OpenWalker/`. Existing profiles from the former name continue using their original folder automatically, without moving or rewriting files. If both names have profiles, the new location takes precedence. A companion `walker.session.json` retains the route, Pokémon and artwork independently of the original host file. All these files belong only to this app; no Pokémon game save is opened or modified. A second file protects the previous complete checkpoint if a write is interrupted. Reopening returns to the home screen with the same route, selected encounters, steps, watts, accepted rewards, settings and RNG state. Incomplete mini-games are abandoned; previously paid fees are not refunded.

Desktop testing with `--course` or `--steps` is nonpersistent by default. Add `--profile PATH` to start a separate persistent test walk, e.g. `--profile yellow --course 22 --steps 10000`; reopen it using just `--profile yellow`. A profile base path names two suffixed files; use a new path for a different route. Snapshot and smoke-test runs never write profiles. Only use one running instance per profile.

On 3DS, the first successful pedometer read establishes a baseline, then subsequent reads credit the increment. Counter resets rebase without awarding the old total. Steps accumulated while the app is not running are counted upon reopening; an offline gap spanning midnight is currently credited to the resume day because exact hour-history attribution still needs verification.

### Portable core only (no SDL2 required)

```sh
cmake -S . -B build-core -DPWX_BUILD_DESKTOP=OFF
cmake --build build-core
ctest --test-dir build-core --output-on-failure
```

### Custom routes and sprite packs

`tools/build_session.py` imports a route JSON and optional sprite-pack manifest or ZIP,
selects three encounters, and exports a compact self-contained session. The
walker reads it without knowing the Pokémon generation or needing the original
catalog. Try the included fictional sample:

```sh
./build/OpenWalker --session examples/custom-session.json --steps 1000
```

See [session format and import instructions](docs/session-format.md) for custom
routes, PNG/indexed sprite packs, persistent custom sessions, 3DS import and
building a session-only binary with no HGSS demo data linked.

## Architecture

- `core/`: platform-independent C++17 walker state, sprite/framebuffer rendering, clock and three-button controller contracts, and placeholder assets.
- `content/hgss/routes/`: host-owned canonical route JSON; optional generated demo table for convenience/migration.
- `tools/`: host-side route/sprite importer and read-only save adapters; not linked into the C++ core.
- `WalkSession`: validated, owned route/encounter/art data consumed by the portable walker, independent of the content catalog.
- `platforms/desktop/`: SDL2 window, keyboard/mouse/gamepad mapping, and simulated step source.
- `platforms/3ds/`: libctru display and D-pad/Circle Pad/A controller implementation.
- `tests/`: deterministic core regression tests and desktop startup/input/render smoke test.
- Future: game-specific save adapters and selection UI, explicit versioned transfer data, transport implementations, route/content packs, Android phones (priority) and Wear OS watches. Keep those separate from the walker game. Phones and watches can implement the same logical `Controller`, `StepSource`, clock, audio and display contracts. Device permissions and background sensor lifecycle stay in their native adapters.

See [gameplay research and milestones](docs/gameplay.md).

Original project code: MIT license. Pokémon and Pokéwalker are the property of their respective rights holders. No original firmware, ROM or extracted artwork is bundled.

### Android (test frontend)

The Android adapter uses the same portable core, a resizable three-button LCD,
and the hardware step counter through a foreground walking service. See
[Android build and device testing](platforms/android/README.md).
