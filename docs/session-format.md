# Host content and walker session format (v1)

The walker is a generation-independent consumer of a self-contained session.
The host (future save selector/adapter) owns the route catalog, unlocked routes,
sprite packs and game compatibility. The walker owns steps, watts and gameplay.
It neither reads a Pokémon game save nor queries a Pokédex.

## Host files

- `content/hgss/routes/`: one canonical JSON file per original route. The 27
  original records and their factual probabilities have not changed.
- `tools/generate_demo_catalog.py`: generates the checked-in demo compatibility
  table from those files. CI verifies it is up to date. This table is optional;
  it only makes standalone demo launches and legacy prototype migration convenient.
- `tools/build_session.py`: validate any route file, choose one of each of its
  three encounter pairs, apply the route's favored-type step reduction, resolve
  optional user-supplied artwork and create a complete session. No rebuild
  required for custom data. A future save adapter may choose the three entries
  itself and produce the session directly.

A route file includes `schema: 1`, opaque `catalog`, `species_namespace`, string
`id`, LCD `name`, `favored_types` (three numeric types), six `encounters` in
A/B/C pair order and one to 64 ordered `items`. Optional host metadata includes
`unlock_kind`, `unlock_watts`, `background_id`, and a relative `background` image
path. Neither the unlock metadata nor six-candidate host selection is required
by the walker.

See [custom route example](../examples/custom-route.json). Arbitrary content
IDs (including the fictional species 50000–50005) are valid. Species, item and
move IDs are 16-bit values scoped to the catalog's ID namespace, not interpreted
as any particular generation by the engine. The host decides how to map them
back to the originating game.

## Sprite pack

A manifest is a host-side JSON file with `schema: 1`, `species_namespace` and
`entries`. An entry contains species ID, optional form/gender/shiny selectors,
and one or more image pairs (the optional box pair is host-only):

```json
{
  "schema": 1,
  "species_namespace": "national",
  "entries": [
    {
      "species": 25,
      "form": 0,
      "large": ["pikachu-large-0.png", "pikachu-large-1.png"],
      "small": ["pikachu-small-0.png", "pikachu-small-1.png"],
      "box": ["box/032-0.rgba", "box/032-1.rgba"]
    }
  ]
}
```

Paths are relative to, and must remain inside, the pack directory. More-specific
matching entries take precedence; equally specific ambiguous matches are errors.
Large frames must be 64×48, small 32×24, route image 32×24. Frames may be PNGs
(importing PNG requires the optional Python Pillow package) or ASCII-indexed
`.txt` files with one row per line: `0` background, `1` light, `2` mid, `3`
ink, `.` transparent. PNGs are quantized to the four shades with transparency.
The optional `box` pair is 32×32 full-color RGBA8 artwork for the host
PC-box picker, **not** a walker sprite. In canonical `.rgba` files, write
32 rows of 32 eight-digit RRGGBBAA pixels without spaces; alpha 00 is fully
transparent. Optional PNG input uses Pillow and preserves color and alpha.
`tools/box_art.py` resolves the same species/form/gender/shiny selectors;
if box artwork is missing it centers the existing 32×24 small walker
frames in a transparent 32×32 canvas, then uses original placeholders
if no small art exists. Existing packs do not need re-extraction. Box-only
entries are supported by the current host importer; old consumers require
at least one large/small pair per entry. Box frames never enter portable
walk sessions. Eggs are nonselectable and not represented by this species
icon extension. The host picker itself is not yet integrated.

Missing artwork is allowed and falls back to the original project placeholders.
The walker receives only the companion's large/small frames, the three selected
encounters' small frames, Group C's large frames (for later auto-join) and route
art. It does not need the sprite database. No extracted Pokémon artwork is
bundled in this repository.

The [example sprite pack](../examples/sprite-pack/manifest.json) is original
placeholder art for fictional creatures. For a complete HGSS-compatible template
covering all 493 species, download the [original sprite pack template](https://github.com/Coros74/Openwalker/releases/tag/sprite-pack-template-v1)
or generate the latest version (including optional box icons) locally:

```sh
python3 tools/generate_placeholder_pack.py --out placeholder-sprite-pack
python3 tools/sprite_pack.py validate placeholder-sprite-pack
```

It includes individual numbered creature frames in large/, small/ and box/, eight route backgrounds in routes/, PNG previews,
a species manifest and a route-background index. No game artwork is included.
All species use the same original creature art but have individually replaceable
files named NNN-0 and NNN-1. The template index is National ID minus one;
real extractor archive indices may differ, so use the manifest. The same original shared frames and background pixels are compiled into all
walker builds, so a downloaded pack is not required to see a creature or
background. HGSS demo and host preview select a built-in background variant
using the route's host metadata. Custom supplied frames override defaults
for their matching species/form/gender; partial packs fall back to the
built-in art. Existing session caches remain independent of the selected pack
until a new session is created. The example download is for authoring only.

To install an external folder, `manifest.json`, or ZIP into a fresh local
pack directory:

```sh
python3 tools/sprite_pack.py import /path/to/pack.zip --out my-sprite-pack
```

The import checks every distinct referenced frame and route image for correct
dimensions and indexed/RGBA pixels, validates the manifest selectors and safe
relative paths, refuses to overwrite an installed pack, and copies only
referenced assets plus required metadata. User-created source files are
untouched. ZIPs may contain one manifest at their root or inside one top-level
folder; archive links, traversal, unsafe paths, oversized or encrypted
members, and duplicate case-conflicting paths are rejected. The optional
route-background index is mapped by the save adapter; missing backgrounds
fall back to built-in placeholder art. A partial species pack is valid and
unlisted species use the default placeholder. The import API and CLI are
ready for the future platform-specific import/selection UI.

Choose the ZIP itself, an installed directory or a manifest using
`--sprite-pack` on `tools/hgss_save.py preview` and `tools/hgss_transfer.py send`.
The generic `tools/build_session.py` also accepts all three, and an explicit
`--route-sprite` if applicable.

## Single-file asset bundles

Use the Extractor's ZIP output directly. A normal ZIP uses the existing
relative paths, with `manifest.json` for sprites, optional
`route-backgrounds.json`, `walker.theme.json` for interface icons,
`native-sound-scores.json` for sound cues, and an optional
`music/pokewalker-menu.wav` (or a similarly named root WAV, or MP3).
An enclosing folder is also accepted, but packages with multiple competing
roots are rejected. No new manifest or new proprietary format is required.

- Android: Settings gear → **Import OpenWalker asset pack (ZIP)**. Supported
  assets are validated in private staging storage before switching selections.
  Missing components preserve the import already installed. The demo's
  Bulbasaur artwork, the current three route encounters (including battle,
  existing/new catches and a joining companion), route background, icon theme
  and sound effects apply immediately. Manifest selection uses species ID plus optional
  form/gender/shiny specificity independently for each frame size; missing
  entries fall back to the session artwork. Earlier imported ZIPs work on
  restart, without re-extraction. The full sprites/box icons/routes and
  optional menu track are available in the Android graphical save preview. An activated
  walk retains its pinned art.
  ZIP only the desired components to update individual assets. Earlier
  loose-file imports remain installed. **Restore default assets…** groups the
  independent artwork, interface and sound reset controls.
- PC host tools (Python 3.10+): validate/install all recognized components
  with one command, into a new local directory:

  ```sh
  python3 tools/asset_pack.py validate /path/to/pack.zip
  python3 tools/asset_pack.py import /path/to/pack.zip --out my-assets
  ```

  Sprite assets use the same paths as the manifest. The imported interface and
  sound files have their original names; the music folder contains a validated
  local track with its host playback settings. To use the icon/sound files in
  the desktop walker, pass `--theme my-assets/walker.theme.json` and
  `--sound-theme my-assets/native-sound-scores.json` when present. On 3DS, copy
  those present JSON files beside its profile as previously documented. These
  frontends do not yet have a graphical bundle selector.
- The ZIP is local user-owned content, not a Pokémon save, walk transfer,
  game ROM or firmware update. Original saves, active sessions and source
  files are never overwritten by an import. Bounded extraction checks paths,
  entry counts, sizes, duplicates and data integrity; only supported asset
  types are used. Missing or unsupported archive members do not trigger
  arbitrary file copying into profile paths. A firmware reference dump does
  not become playable just because it is ZIP-compressed.



## Walker interface theme

The optional `ui` field in a sprite pack names individually replaceable static walker
icons. See [UI themes](ui-theme.md) for the local, independent theme manifest,
platform loading and editable source format. It never changes session content.

## Local menu music

[Host-menu music import](menu-music.md) is a separate local configuration.
Audio files, loop settings, music volume and enable/disable state are never
serialized in a portable walker session.

## Self-contained session JSON

Root:

- `schema`: integer 1.
- `catalog`: opaque ID namespace for game data.
- `species_namespace`: optional sprite/species ID namespace (defaults to catalog).
- `trainer`: object with display `name`. Host-specific metadata may be retained
  here without being interpreted by the walker.
- `route`: object with opaque string `id`, `name`, ordered `items`, and optional
  `art` (32×24 flattened row-major indexed pixel string).
- `companion`: Pokémon record with `species`, `name`, `level`, optional
  `held_item`, `form`, `gender`, `shiny`, `moves` (four IDs), `friendship` and
  `art`; or JSON `null` for an empty walker. The prior route and encounters
  remain available in an empty session.
- `encounters`: exactly three already selected records in priority order A/B/C.
  Each uses the Pokémon record fields plus `minimum_steps` and `chance` (0–100).
  Optional art object contains `large` and/or `small` arrays of two flattened
  frame strings each. The final C rule must have 0 minimum steps and 100 chance.
- Item rule: `id` (nonzero), `name`, `minimum_steps`, `chance`. The last rule is
  the 0-step/100-chance fallback.

Labels use the current LCD's printable ASCII subset (1–22 characters);
IDs/namespaces are at most 80 characters. Integers are unsigned bounded values.
Session documents are at most 128 KiB, parsed with depth, node, string and
field size limits, reject duplicate keys, unknown schema versions, trailing
data and malformed sprite sizes/pixels. Unknown fields remain in the cached
document but are not interpreted as gameplay commands. A `WalkSession` owns
its strings, tables and pixels; `SessionView` borrows them for a game lifetime.
No external filesystem paths are used by the walker JSON itself.

## Try it

Python 3 (standard library for ASCII art):

```sh
python3 tools/build_session.py --route examples/custom-route.json \
  --companion examples/companion.json \
  --sprite-pack examples/sprite-pack/manifest.json \
  --route-sprite examples/route-sprite.txt --trainer ISAAC --seed 0 \
  --out custom-session.json
./build/OpenWalker --session custom-session.json --steps 1000
```

The prebuilt [sample session](../examples/custom-session.json) is identical.
For a persistent separate walk, use:

```sh
./build/OpenWalker --session custom-session.json --profile custom-walk --steps 1000
./build/OpenWalker --profile custom-walk
```

For a new 3DS local profile only, copy a session to
`sdmc:/3ds/OpenWalker/incoming-session.json`; it is read on first launch. A pending incoming session in the former `PokewalkerX` folder is also supported when there is no active profile or new incoming file. Existing profiles remain in their original directory; there is no automatic file move. An
existing walk is never replaced by an incoming file. Future transfer/return
operations will remain separate.

For an executable without the built-in HGSS demo catalog (a host-supplied or
previously retained session is required):

```sh
cmake -S . -B build-session -DPWX_WITH_HGSS_DEMO=OFF -DPWX_BUILD_TESTS=OFF
cmake --build build-session
make -C platforms/3ds clean
make -C platforms/3ds DEMO=0
```

## Persistence and migration

A persistent profile caches the entire validated session in
`BASE.session.json` before the first checkpoint, using a temporary file and
rename. The v7 57,344-byte CRC-protected profile (also reads 20,480-byte v6, 816-byte v5, 184-byte v4 and 160-byte v1–v3) stores a 64-bit fingerprint of
the exact retained document, plus counters, settings, RNG, collection indices
and optional device step baseline. The walker can restart with the original
host file and catalog absent. Missing, unreadable or mismatched cached content
is rejected rather than mixing a checkpoint with a different route. Use a
new profile base for another session. The hash detects accidental mismatches,
not a cryptographic signature; operate one process per profile.

Legacy v1/v2 demo profiles are reconstructed by the optional HGSS demo host
adapter using their existing course, seed and types, then cached and migrated
without losing their counters or collections. A session-only build cannot
reconstruct a legacy profile; launch the demo-enabled build once to migrate it.
No real Pokémon save is modified. A received/generated companion after an empty
walk and the return-to-game result package are subsequent gameplay/adapter
milestones; keeping all the needed art in the cached session enables them.

Optional boolean `fixed_facing` on a companion or encounter prevents mirroring its small walking sprite. It defaults to false. An empty session can auto-join its retained Group C encounter; the local checkpoint keeps the generated identity and timers, without changing the original retained JSON.

The local walk diary and one-time lifetime-step reward flag are stored with the same checkpoint. The diary uses the retained session for route/trainer/encounter details and does not encode any original game save layout.
