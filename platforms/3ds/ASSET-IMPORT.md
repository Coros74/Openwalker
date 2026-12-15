# Importing a ZIP on 3DS

1. Copy the OpenWalker asset ZIP to the 3DS SD card. The browser starts
   in the OpenWalker app folder (usually `/3ds/OpenWalker`), so that's a
   convenient place to put it. You don't need to unzip it.
2. Press **SELECT** on the walker screen, use the D-pad to select a ZIP,
   and press **A** to open it. Use **X** to jump to the SD card root.
3. Press **A** again to import. The confirmation says what was applied.
   Press **A** or **B** to return to the walker. No restart is needed.

This first native importer installs interface icons (`walker.theme.json`)
and sound effects (`native-sound-scores.json`). It handles both components
together or separately, at ZIP root or within one wrapping folder. A new
icon-only ZIP keeps the prior sounds, and vice versa. A full Extractor ZIP
that includes either component can be selected as-is. Pokémon/route
PNG artwork and picker music are not installed by this screen yet. A
sprites-only ZIP reports that there are no native icons or sounds to install.

Existing loose icon/sound files remain supported as fallbacks. Imports are
stored separately from game saves, transfer journals and walk progress.
The archive parser opens bounded components directly; it never extracts
arbitrary filenames onto the SD card. Both supported components must
validate before either changes. Two alternated checksummed copies let a
damaged or interrupted write fall back to the previous valid settings.

Native builds need devkitPro's `3ds-zlib` package, which provides both
zlib and minizip. Install it with `dkp-pacman -S 3ds-zlib` if necessary.
