# Test a local stroll on 3DS

OpenWalker starts on the walker as usual. Press **Y** from the walker to
open **Manage Game Saves**. Browsing a save never writes to it.

**Test copies only.** Fully close TWiLight Menu++/the game first. Copy an English
HGSS raw save to an unused numbered slot, for example `HeartGold.sav1`.
Do not overwrite a numbered slot already in use. This build only allows
writing to `.sav1`–`.sav9`; an ordinary `.sav` remains suitable for preview.

1. Browse the SD card to the save. TWiLight Menu++ often puts saves in a
   `saves` subfolder alongside the ROM files, but the browser does not
   assume a particular layout. Use **Up/Down** and **A** to navigate. **B**
   goes up, **X** returns to the SD root, and **Y** refreshes the listing.
   The browser shows folders, `.sav` (S0), and numbered TWiLight Menu++
   saves `.sav1`–`.sav9` (S1–S9), case-insensitively. It limits very large listings.
2. Open a raw **512 KiB** HeartGold or SoulSilver save, not a save state.
   Check the game, trainer, boxed entries and unlocked-course count.
3. Press **A** to open the PC. Use **L/R** to change boxes and the **D-pad** to
   move through the actual 6×5 slot grid on the bottom touch screen. Tap a slot
   to highlight it, or tap the box arrows to change boxes. Imported walker
   sprites are shown when available; species numbers serve as a fallback. The
   top screen shows information for the current selection. Eggs are shown but cannot be selected.
   Invalid individual records are omitted and counted on the summary.
4. Use **A** or the on-screen confirmation control to choose a Pokémon,
   then select an unlocked course with the directional buttons or touchscreen. If the native
   walker slot appears occupied or unknown, the preview warns about it.
   On an empty walker, confirm **Start** after reading the close-game warning.
   The save changes only after verified backup and checkpoint preparation. **B** returns one level at
   a time; at the SD root it returns to the walker.

5. Walk with the Pokémon and gain some steps, Watts or rewards. Choose
   **Connect → Return → Local Save**, or press **Y**. Select the same
   disposable save, review the rewards, then confirm. **B** cancels before
   writeback. Reopen that numbered save from TWiLight Menu++ to inspect it.
6. If power or storage interrupts a transfer, do not open that game save
   until OpenWalker has resumed. Keep the copy and backups intact; use **Y**
   after closing the game to explicitly resume the pending operation.

The verified original is archived under this installation's `backup` folder.
The local transfer journal preserves the save identity and snapshots, and
checks for a prior successful commit before retrying. Cartridge/flashcart
access is not included. The walker-only `DEMO=0` build omits local save access.
**X** is still the optional network diagnostic, not a Pokémon transfer.

## Walker startup

The normal native app opens an unregistered empty walker on a fresh install.
Steps and settings persist independently of any linked stroll. Opening the
app never creates a demo Pokémon or grants unlinked route rewards. Old
prototype demo files and genuine imported sessions are left intact; an old
demo no longer appears as the active walker, including the oldest session
format that omitted route artwork. Old demo settings migrate to idle without
carrying over test rewards. Y opens the save picker or resumes a local transfer; X opens the optional synthetic Wi-Fi test; SELECT imports assets.

## Wireless departure/return test (3DS host, Android walker)

With the signed Android Wi-Fi-enabled test build and the 3DS CIA/3DSX,
use a disposable copy of an English raw HGSS save with numbered `.sav1`
through `.sav9` extension. Do not overwrite an existing numbered save.
Close the game/emulator before selecting the source or confirming a write.
The original `.sav` is deliberately not writable through this test UI.

- In the Android walker, open Connect and receive a Pokémon from a game.
- On 3DS, press **Y**, select the copied save, Pokémon and route, press
  **Start** on the review panel, then **X** to use Wi-Fi rather than local.
  Choose the receiver via discovery or enter its IP. Confirm all eight
  code groups on both devices, review the incoming Pokémon on the phone,
  then explicitly commit on the 3DS. The game save remains on the 3DS.
- To return, close the game, press **R** on 3DS and **A** to receive a
  return, choose the same numbered save (it can move folders), then use
  the Android walker's Return to game / another device option. Confirm the
  matching pairing code. Review and confirm the journal on 3DS, then wait
  for Android to verify the host's receipt before resuming gameplay.
- If Wi-Fi drops while departing, press **R**, then **X** to resume the
  interrupted departure; reconnect the same receiving phone. If an already
  authorized return is interrupted, use **R**, then **Y** to resume it,
  or replay the verified receipt. The walker must retain the frozen results.
  Do not delete the app's transaction or handoff folders. Backups are kept
  in `/3ds/OpenWalker/backup` on the SD card.

These are early hardware tests, not production release instructions. The
opposite native direction (3DS walker receiving from Android host) remains
separate work. The **X** diagnostic remains synthetic and never writes saves.
