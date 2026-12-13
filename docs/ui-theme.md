# Replaceable walker interface icons

All 37 currently drawn discrete UI visuals have stable named slots in
[`ui_icons.def`](../core/include/pwx/ui_icons.def), covering menu pictograms
and selections, home status, battery, inventory item and Poké Ball icons,
cursors and arrows, follower emotion, dowsing grass, radar grass/indicators,
battle HP and ball, fallback creature, settings volume symbols and peer note.
Dynamic numeric text, labels, layout borders, route backgrounds and species
art remain their existing independent drawing/content systems. This is an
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
- Android: use the device **Theme** button and choose the self-contained
  JSON file. Android validates the entire file before installing it in
  app-private storage. Restore default icons from the same button. This
  does not clear steps, Watts or the walk's Pokémon.

Graphics belong to the walker device, not to the remote session. No theme
contents enter a walk activation, trainer exchange or return result. A
partial theme works even without any external species/route sprite pack.

## Authentic native assets

The optional Extractor's US HGSS menu UI mode resolves verified original
overlay 112 source pointers from the supplied ROM, independently of the
firmware. The game builds the entire EEPROM UI region and a 16-entry sound
score archive at transfer time. The extractor exports a first set of 27
mapped icons as a ready-to-use theme; native assets are resized only when
necessary for the existing slot. Unsupported visuals retain our original
default. It also exports all 16 native score records as data for a future
sound player. The native scores are **not yet playable theme sounds**. The
walker continues to use the existing default beeps and volume controls.

A separate local known-hash 48 KiB firmware extraction mode produces six
resident graphics, the original font sheet and timer metadata. Those
resident startup/connect assets do not all have equivalents in the
current OpenWalker layout. Only named mapped HGSS icons are currently
applied automatically; subsequent firmware-native cutscenes/font/sound
support remains separate. No ROM, firmware, proprietary icons or notes are
bundled, and there is no live hardware reading/writing.
