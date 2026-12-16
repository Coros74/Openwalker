# Importing a ZIP on 3DS

1. Copy the OpenWalker asset ZIP to the 3DS SD card. The browser starts
   in the OpenWalker app folder (usually `/3ds/OpenWalker`), so that's a
   convenient place to put it. You don't need to unzip it.
2. Press **SELECT** on the walker screen, use the D-pad to select a ZIP,
   and press **A** to open it. Use **X** to jump to the SD card root.
3. Press **A** again to import. The confirmation says what was applied.
   Press **A** or **B** to return to the walker. No restart is needed.

The native importer installs National Dex Pokémon art (`manifest.json`),
HGSS route backgrounds (`route-backgrounds.json`), interface icons
(`walker.theme.json`), and sound effects (`native-sound-scores.json`).
It accepts a full Extractor ZIP or individual categories, at ZIP root
or within one wrapping folder. An icon-only import leaves installed
sounds and all other categories untouched.

An unregistered walker has no Pokémon or route yet. Imported art is
available to the save picker and for future native walk departures; artwork
for an activated session remains as selected by the sending host. The graphical PC box preview prefers imported 32×32 full-color box icons
(PNG or RGBA text; native DS palette colors and transparency), then falls
back to small or scaled large monochrome walker sprites. Box-only packs
preserve installed walker sprites, and vice versa. Re-import an existing
Extractor ZIP containing box icons to enable them after updating. Route
descriptions from custom packs are not installed on 3DS yet. The Extractor's
16-bit PCM picker WAV is imported and streamed in the PC boxes, route
picker and stroll preview, with its embedded loop start/end when present.
It is silent in the walker, SD browser and welcome screen. MP3 is skipped
on 3DS. If an earlier import skipped the track, select the original ZIP
again or import a WAV-only ZIP; a ZIP without music leaves it alone.

Existing loose icon/sound files remain supported as fallbacks. Imports are
stored separately from game saves, transfer journals and walk progress.
The archive parser opens bounded components directly; it never extracts
arbitrary filenames onto the SD card. Artwork and sound scores validate together before
applying. The WAV streams into a separate staged file and is published only
after ZIP CRC and PCM format validation; failed music preserves the prior
track. Two alternated checksummed copies let a
damaged or interrupted write fall back to the previous valid settings.

Native builds need devkitPro's `3ds-zlib` (including minizip), `3ds-libpng`,
and `3ds-jansson` packages. Install them with
`dkp-pacman -S 3ds-zlib 3ds-libpng 3ds-jansson` if necessary.
