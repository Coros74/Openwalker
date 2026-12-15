# Preview a TWiLight Menu++ save on 3DS

OpenWalker starts on the walker as usual. Press **Y** from the walker to
open **Manage Game Saves**. This preview does not modify a game save,
create a backup, or initiate a transfer.

1. Browse the SD card to the save. TWiLight Menu++ often puts saves in a
   `saves` subfolder alongside the ROM files, but the browser does not
   assume a particular layout. Use **Up/Down** and **A** to navigate. **B**
   goes up, **X** returns to the SD root, and **Y** refreshes the listing.
   The browser shows folders, `.sav` (S0), and numbered TWiLight Menu++
   saves `.sav1`–`.sav9` (S1–S9), case-insensitively. It limits very large listings.
2. Open a raw **512 KiB** HeartGold or SoulSilver save, not a save state.
   Check the game, trainer, boxed entries and unlocked-course count.
3. Press **A** to open the PC. Use **L/R** to change boxes and the **D-pad** to
   move through the actual 6×5 slot grid on the top screen. Imported walker sprites
   are shown when available; species numbers serve as a fallback. The bottom
   screen shows the selected entry’s name, species and level. Eggs are shown but cannot be selected.
   Invalid individual records are omitted and counted on the summary.
4. Use **A** to preview a Pokémon and an unlocked course. If the native
   walker slot appears occupied or unknown, the preview warns about it.
   There is no departure button in this build. **B** returns one level at
   a time; at the SD root it returns to the walker.

Use a disposable copy when testing. Cartridge and flashcart-specific access
and save writes are outside this preview. The ordinary native build includes
the preview; the walker-only `DEMO=0` build omits it. The optional Wi-Fi test
still uses **X** from the walker, not from inside Manage Game Saves.

The host library also contains a verified backup helper for the future
departure/return transaction. It exclusively reserves a dated subfolder
within `sdmc:/3ds/OpenWalker/backup`, flushes and reopens the complete
512 KiB backup, checks exact bytes and writes a completion marker only
on success, including the source path to identify the backup. This helper is **not** called by the read-only preview. The
pure inactive-sector write-plan helper orders chunk bodies before
footers; it does not write a file, authorize a retry, or replace a durable
transaction journal. Real transfer and safe writeback remain separate
work and require device testing.

## Walker startup

The normal native app opens an unregistered empty walker on a fresh install.
Steps and settings persist independently of any linked stroll. Opening the
app never creates a demo Pokémon or grants unlinked route rewards. Old
prototype demo files and genuine imported sessions are left intact; an old
demo no longer appears as the active walker. Y opens the read-only save
picker; X opens the optional synthetic Wi-Fi test; SELECT imports assets.
