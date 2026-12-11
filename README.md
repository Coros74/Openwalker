# PokewalkerX
An independent, open-source reimplementation of the Pokéwalker experience, designed to work across devices and connection methods. Not affiliated with Nintendo, Game Freak or The Pokémon Company.

## First prototype: the walker screen

The 96×64 virtual LCD draws an animated 64×48 Pokémon placeholder (two frames), a separate 32×24 route sprite, status marks and a step counter. The menu is navigated with just three logical buttons. Every sprite is a replaceable, indexed-pixel view; the included demo artwork is original placeholder art, not extracted game assets.

- **Left / Right**: navigate menus (from home, enter at Settings / Poké Radar)
- **Enter, Space or A**: confirm (from home, opens the menu at Connect)
- Desktop gamepad: D-pad or left joystick, A
- Desktop mouse: click one of the three onscreen buttons
- **S**: simulate 20 steps in the desktop demo; not a game control
- **Esc**: exit the desktop window

The demo starts with an illustrative 367-step count, increments watts at one per 20 steps, and follows the original six-item menu navigation. Trainer Card shows local time and seven days of history; step and watt caps and day/hour rollover follow the original rules. Dowsing is playable: six grass patches, two chances, a near/far hint, 3 W per use, and three item slots with replacement on the fourth find. All 27 original courses supply the real item thresholds and odds. Poké Radar is playable for 10 W: search four grass patches, then attack, evade or catch a wild Pokémon. Each course includes its six original encounter records, three selected per walk, step thresholds and favored-type step bonus. The battle uses four HP, response probabilities, three catch checks, and a separate three-Pokémon capture inventory. Settings, friend inventory and special events are pending. Real step tracking, session persistence, save integration and wireless communication are not yet implemented. The eventual walker will use game-supplied sprite data.

### Desktop (Windows/Linux)

A C++17 compiler, CMake 3.16+, and SDL2 development headers/libraries (2.0.18+).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/PokewalkerX
```

For standalone testing, the desktop demo accepts any original course ID (including special courses) and an optional starting step count. This is not the eventual game/save selection interface or an unlock bypass in a real save.

```sh
./build/PokewalkerX --list-courses
./build/PokewalkerX --course 22 --steps 10000   # Yellow Forest
```

On Windows, the executable is `PokewalkerX.exe` (may be under `build/Release/` with the Visual Studio generator). GitHub Actions provides a portable Windows prototype with the required DLLs.

### Native Nintendo 3DS homebrew

Install devkitPro's 3DS toolchain (`3ds-dev`), set `DEVKITPRO`, and run:

```sh
make -C platforms/3ds
```

Copy `platforms/3ds/PokewalkerX.3dsx` to the SD card and launch with the Homebrew Launcher. D-pad or Circle Pad navigates, A confirms, START exits. The top screen renders the same virtual LCD at integer scale.

### Portable core only (no SDL2 required)

```sh
cmake -S . -B build-core -DPWX_BUILD_DESKTOP=OFF
cmake --build build-core
ctest --test-dir build-core --output-on-failure
```

## Architecture

- `core/`: platform-independent C++17 walker state, sprite/framebuffer rendering, clock and three-button controller contracts, and placeholder assets.
- `content/hgss/`: original-course gameplay data, kept separate from the portable engine.
- `platforms/desktop/`: SDL2 window, keyboard/mouse/gamepad mapping, and simulated step source.
- `platforms/3ds/`: libctru display and D-pad/Circle Pad/A controller implementation.
- `tests/`: deterministic core regression tests and desktop startup/input/render smoke test.
- Future: game-specific save adapters and selection UI, explicit versioned transfer data, transport implementations, route/content packs and native Android frontend. Keep those separate from the walker game.

See [gameplay research and milestones](docs/gameplay.md).

Original project code: MIT license. Pokémon and Pokéwalker are the property of their respective rights holders. No original firmware, ROM or extracted artwork is bundled.
