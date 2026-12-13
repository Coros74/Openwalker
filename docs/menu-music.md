# Local host-menu music

Optional music belongs to the host selection/transfer interface, not the
portable 96×64 walker. It is not included in activation sessions, return
packages, save files, or the default sprite pack. Walker beeps and their
volume remain independent. The eventual graphical host picker will provide
a file selector, play/stop and separate music volume controls.

The current host-side import API and command accept ordinary MP3 or
uncompressed mono/stereo PCM WAV, including the ready-to-use
`pokewalker-menu.wav` emitted by the optional Extractor operation. No conversion
is needed after extraction.

```sh
python3 tools/menu_music.py import /path/to/pokewalker-menu.wav --out local-menu-music
python3 tools/menu_music.py settings local-menu-music --volume 50
python3 tools/menu_music.py settings local-menu-music --disable
python3 tools/menu_music.py inspect local-menu-music
```

On Windows use `py -3` in place of `python3`. The source is unchanged. Import
creates a new local directory; it cannot overwrite an existing track. The
directory holds the original audio bytes as `track.wav` or `track.mp3` and
`music.json` schema 1: format, sample rate, channels, sample-frame length,
SHA-256, independent enabled flag and volume (0–100). This is host-only
playback configuration, not a core game settings or session change.

A WAV's first supported integral forward `smpl` loop is preserved in the
audio bytes and represented as `[start, endExclusive]` sample-frame indices
in metadata. Future players should play the introduction once, repeat that
segment, and use a whole-track loop when no native loop exists. MP3's frame
count is structural (may include encoder delay/padding); actual decoding
and gapless playback are platform-adapter responsibilities. Supported input
is bounded to 64 MiB and 20 minutes; malformed or incompatible inputs fail
closed. No decoder is executed during import.

The [Extractor](https://github.com/Coros74/Openwalker-Extractor) can render
the verified HGSS menu sequence from a user's own game with an optional
local DualRip CLI. It outputs a loop-annotated PCM WAV, not raw sequence
data; users can also import their own music without any extractor or
renderer. Nothing requires a ROM at playback time. Do not distribute the
extracted game audio.

**Status:** Import and independent settings are implemented and tested on
generated audio, including actual sequencer-produced looped WAV. The
graphical picker, audio playback adapter and physical-device testing remain
future work. No copyrighted music is bundled.
