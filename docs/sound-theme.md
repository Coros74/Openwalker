# Optional native sound themes

The companion [OpenWalker Extractor](https://github.com/Coros74/Openwalker-Extractor)
exports `native-sound-scores.json` with its optional US HGSS UI extraction.
This is a device-local file, not part of a walk or save transfer. You can use
the exported file directly; no firmware image, audio converter, or music
track is needed. Nothing from the original game is shipped in OpenWalker.
The host selection-screen music is a separate setting.

- Android: tap **Settings (⚙) → Import OpenWalker asset pack (ZIP)** and
  select the Extractor ZIP, or a ZIP containing just the sound JSON.
  **Restore default assets… → Restore default sound effects** removes only
  the audio replacement.
- 3DS: place `native-sound-scores.json` beside the walker profile in
  `/3ds/OpenWalker/` (or the existing legacy profile directory), then restart.
  Alternatively use `walker.sound.json`, which takes precedence.
- Windows/Linux: launch `OpenWalker --sound-theme /path/to/native-sound-scores.json`.
  To remember a theme without an option, place it beside your profile as
  `BASE.sound.json` (where BASE is the profile base path). Restart after editing.

Volume Off/Low/High still controls both default and custom sound effects.
Invalid files are rejected or ignored, with the built-in sounds preserved.
Missing slots use original synthesized fallback beeps; replacing sounds
does not change the separately imported icon theme.

## Authoring

The named, versioned score document uses unsigned duration/pitch byte pairs.
Here is an original synthetic example (not a score from HGSS):

```json
{"schema":1,"format":"native-duration-pitch-pairs","scores":{
  "move":[120,123,6,2,0,127],
  "confirm":[120,123,6,12,0,127]
}}
```

Slots: `confirm`, `back`, `move`, `radar-response`, `failure`, `found`,
`completion`, `success`, `score-8`, `peer-play`, `battle-encounter`, `hit`,
`dodge`, `critical`, `escape`, `throw`. The reserved score-8 is accepted for
compatibility but is not currently triggered by an identified game event.
All other slots are mapped to corresponding current game states or inputs.

At 24 duration units per quarter note, command 123 sets tempo; pitch 125
is a rest; 126 repeats and 127 ends. The high bit controls legato.
The interpreter uses the measured 42 timer compare counts and native
32768 Hz watch-clock arithmetic from the documented
[firmware buzzer implementation](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/src/application/pw_buzzer.c)
and [note format](https://github.com/lumirth/pw/blob/6dc7bc09950078fa3fe0dffa4dae34e9549a99da/include/score.h).
It synthesizes 16 kHz mono square-wave PCM, including quiet separators,
rests, legato and final-period silence. Source-device output amplitude,
pin timing and physical piezo response are approximated. Each cue starts
with default tempo; a repeat is rendered as one finite cycle. The first
pitched note starts audibly rather than depending on a preceding hardware
timer state. The file limit is 16 KiB; each cue is limited to 240 bytes
and 8 seconds of audio. Invalid or unsupported commands are rejected
rather than performing unbounded playback or reading beyond the pitch table.

The exact game cue and animation timing and physical native sound have not
yet been verified against real hardware. Test fixtures are synthetic.
