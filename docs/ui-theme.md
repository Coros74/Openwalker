# Replaceable walker interface icons

The 117 supported visual slots have stable names in
[`ui_icons.def`](../core/include/pwx/ui_icons.def), covering menu pictograms
and selections, home status, battery, inventory item and Poké Ball icons,
cursors and arrows, follower emotion, dowsing grass, radar grass/indicators,
battle HP and ball, fallback creature, settings volume symbols and peer note.
Main-menu title rasters, full navigation arrows, cursor frames, decimal glyphs,
Watts symbol and slash are also replaceable. Other dynamic text, labels,
layout borders, route backgrounds and species art remain independent. This is an
art replacement interface, not a gameplay or layout change. Native assets
larger than the current layout can be fitted to the slot; future layout
improvements can introduce new versioned slots.

The version-1 **self-contained** local theme JSON has a schema and an
`icons` object. Each named slot is a flat row-major string of its specified
width × height pixels. `0` is LCD background, `1` light, `2` mid, `3` ink,
`.` transparent. Missing icons use original defaults; malformed, oversized
or unknown-slot runtime themes are refused as a whole and the built-in
theme remains available. The parser limits the document to 64 KiB. The
[original full theme](../examples/ui-theme.json) matches the original
renderer exactly (including transparency). No official game graphics
are included.

For editable files, a schema-1 main sprite pack manifest may have:

```json
{"schema":1,"ui":{"menu.radar":"ui/radar.txt","inventory.pokeball":"ui/ball.png"}}
```

This can also be a standalone authoring manifest, without Pokémon entries.
Each path is relative to the pack and validated against the slot dimensions.
Current sprite-pack validation/import also preserves referenced UI assets.
Create an original editable template, or compile an existing custom pack:

```sh
python3 tools/ui_theme.py template --out ui-template
python3 tools/ui_theme.py compile ui-template --out walker.theme.json
python3 tools/ui_theme.py validate walker.theme.json
```

The normal placeholder generator includes the same original icons under
`ui/`. Existing placeholder release and older sprite packs still work
without these optional assets. No theme is needed for defaults.

## Use a theme

- Windows/Linux: pass `OpenWalker --theme /path/to/walker.theme.json`, or put
  it beside the profile at `BASE.theme.json` (e.g. if `--profile test/walker`,
  use `test/walker.theme.json`). `--dump-theme` prints the stock editable
  self-contained theme. Theme can change between runs without touching the
  active profile or the retained session/transfer fingerprint.
- 3DS: copy `walker.theme.json` to `/3ds/OpenWalker/` on the SD card (or
  the prior PokewalkerX folder if the app uses that legacy profile). Remove
  only this local theme file to restore defaults.
- Android: use the device **Settings (⚙)** button and choose **Import OpenWalker
  asset pack (ZIP)** to apply the included theme along with other components.
  A ZIP containing only the self-contained JSON theme is also supported.
  Android validates the theme before installing it in app-private storage.
  **Restore default assets… → Restore default interface icons** resets only
  the theme, without clearing steps, Watts or the walk's Pokémon.

Graphics belong to the walker device, not to the remote session. No theme
contents enter a walk activation, trainer exchange or return result. A
partial theme works even without any external species/route sprite pack.

## Authentic native assets

The optional Extractor's US HGSS menu UI mode resolves verified original
overlay 112 source pointers from the supplied ROM, independently of the
firmware. The game builds the entire EEPROM UI region and a 16-entry sound
score archive at transfer time. The extractor exports a set of 107
mapped icons as a ready-to-use theme; native assets are resized only when
necessary for the existing slot. Unsupported visuals retain our original
default. It also exports all 16 native score records as a directly importable
local sound theme. See [sound themes](sound-theme.md) for instructions,
format, fidelity limits and independent volume controls.

A separate local known-hash 48 KiB firmware extraction mode produces six
resident graphics, the original font sheet and timer metadata. Those
resident startup/connect assets do not all have equivalents in the
current OpenWalker layout. Only named mapped HGSS icons are currently
applied automatically; subsequent firmware-native cutscenes/font
support remains separate. No ROM, firmware, proprietary icons or notes are
bundled, and there is no live hardware reading/writing.

The home status strip reuses `inventory.pokeball` and `inventory.item` at their
native 8×8 size, so it works with existing themes. It displays three caught
Pokémon slots followed by three item slots, leaving unoccupied slots empty.
The old `home.steps` and `home.watts` keys are still accepted for compatibility,
but no longer draw unrelated symbols in those slots.

For the full 8×8 musical note, use `peer.note-full` from a new extraction.
Older 3×5 `peer.note` artwork still loads; use the new key to avoid losing fine
strokes in downscaling.

The home speech bubble appears only during a follower offer, at the original
24×16 dimensions and coordinates. The seven `feeling.*` slots are separate
native rasters, selected by event rather than a static clock icon.
Older `social.exclaim` and `social.bored` overrides work when the corresponding
new slot is missing. The always-on placeholder clock is gone; only explicitly
imported legacy `home.clock` art is still shown while idle. The original
musical-note/feeling bubble indicates a follower interaction, not a permanent
status symbol. With No Sleep, returning after logical display inactivity or
pressing a button after that interval still makes a follower-offer check
possible; unattended rendering never repeatedly rolls rewards.

### Android Pokémon artwork

For all currently selected route encounter species as well as the companion,
choose **Import OpenWalker asset pack (ZIP)** in the Settings gear. The
installed manifest maps National species IDs, forms, gender and shiny
selectors to both animation frames. This applies the appropriate small sprite
in battles and in caught-Pokémon inventory, and the large pair for a
possible joining companion. Already-caught Pokémon use the same mapping.
The demo also reads the imported course background from `route-backgrounds.json`
for the home and Dowsing screens. Previous ZIP imports are applied automatically
when the app starts.

The Android demo uses species ID 1 (Bulbasaur), with placeholder art until
you import local sprites. The same ZIP importer supplies companion and
encounter art; there is no separate demo-only import button. Successful
imports refresh and wake the virtual LCD immediately, even if its timer
expired while the file picker was open. No app restart is required; normal
inactivity sleep still applies. Existing loose-file imports remain installed.
Use **Restore default assets… → Restore default Pokémon and route artwork** if desired.
Activated host sessions continue to supply their own pinned companion and
route art. The ZIP can also include interface icons and sound effects.

## Full-size main menu

The main menu now lays out the six 16×16 pictograms on the original shallow
arc, with a single 8×8 animated selection marker above the chosen icon.
New 80×16 `menu.label-*` slots include the heading frame and text; the
8×16 `menu.navigation-*` slots and `lcd.digit-0` through `lcd.digit-9`,
`lcd.slash` and `lcd.watts` use their full original raster dimensions.
The original defaults are independently drawn. If a user imports the new
theme from their own HGSS ROM, these exact menu artwork cells are rendered
without shrinking, and the decimal cells are assembled from the live Watts
balance. Previously extracted and authored themes still load; the old
miniature navigation, selection and other slots are accepted. The main
menu now uses the full-size slots, with readable fallbacks when missing.
Update OpenWalker before importing a theme exported by the updated Extractor.

Layout coordinates and the full-size resource fields were cross-checked
against the reconstructed [main menu renderer](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_pictogram_menu.c)
and [HGSS UI transfer table](https://github.com/pret/pokeheartgold/blob/1d3ed07c1eb41af5943ac525e734a7217600e243/asm/overlay_112.s).
No original raster data was copied into OpenWalker.

## Trainer Card and Settings

The current trainer card reuses the native title frame and full-size arrows,
with independent trainer/course icon cells, mixed-case live names and
native-sized clock digits (including colons). Previous-day cards use the
boxed DAYS, STEPS, and TOTAL DAYS cells with firmly aligned labels and
right-aligned decimal counters. The final history page omits the next arrow.
The Settings screen shares the original title and uses boxed SOUND and SHADE
labels, a right-pointing cursor, three illustrated volume choices, and the
same repeated LCD contrast sample in all ten cells. The cursor follows the
current setting; the LCD palette changes as before. The return arrow,
cursor variants, label rasters, trainer/course icons and sample are optional
theme overrides. Names and values remain session-specific, never extracted
as fixed text. Existing themes fall back to independent original drawings.

Coordinates were cross-checked with physical hardware reference photos and
the reconstructed [trainer card](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_trainer.c)
and [local settings](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_local_settings.c)
renderers. Full-size raster pointers were verified against HGSS overlay 112.

## Battle, Dowsing and Pokémon/Items

The inventory detail uses the full native common menu title and return arrow,
the three capture / item columns, animated full-size selection markers,
the 32×24 creature or treasure preview, and a boxed left-aligned live name.
The friend inventory uses its separate gift image.

Dowsing uses the native LEFT label, decimal cell, six grass patches, upward
cursor, and treasure marker. Failed searches reveal the target only when all
attempts are used; found items display a joined two-row text panel. Battle
uses the opponent's small art on the upper left and companion on the lower
right; only remaining HP segments are shown. Encounter and catch outcomes
use joined name/message panels, and the full 96×32 ATTACK / EVADE / CATCH
panel is shown when choosing an action. Native-sized radar indicators and
message rasters are supported as well. The local theme includes optional
19 minigame message slots; the renderer adds their borders. Dynamic item
and creature names come from the current session. Previous themes continue
to load using independently drawn fallback graphics for the new slots.
This is a visual pass, not a new battle/loot RNG. The Radar-to-battle entrance
now closes the LCD in four 8-pixel steps, opens on the walking creature,
then slides the wild creature in from the left before showing its name and
HP. The approximately 3.25-second presentation follows the recorded
physical walker sequence; input is ignored until the encounter is ready.
The animation does not change encounter selection, reward logic, or save data.

Coordinates and assets were cross-checked against physical reference
photos, the reconstructed [battle](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_battle.c),
[Dowsing](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_dowsing.c),
[radar](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_pokeradar.c)
and [inventory](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_pack.c)
renderers, and the verified HGSS resource transfer table.
