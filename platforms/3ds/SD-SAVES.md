# Test a local stroll on 3DS

OpenWalker starts on the walker as usual. Select **Send to Walker** on
the lower screen with **Up/Down** and **Y**, or tap the card. Browsing a save
never writes to it.

Fully close the game or emulator before sending or returning a Pokémon.
Use an English raw HGSS save. The regular `.sav` and numbered saves such as
`.sav1` and `.sav12` can both be used; use a separate copy if you want to test
without changing your usual save.

1. Browse the SD card to the save. TWiLight Menu++ often puts saves in a
   `saves` subfolder alongside the ROM files, but the browser does not
   assume a particular layout. Use **Up/Down** and **A** to navigate. **B**
   goes up, **X** returns to the SD root, and **Y** refreshes the listing.
   The browser shows folders, `.sav` (S0), and numbered TWiLight Menu++
   saves with any all-digit suffix, case-insensitively. It limits very large listings.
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
   Confirm **Options** after reading the close-game warning. Choose any
   optional enhancements, then Continue and choose **Local (this device)**.
   The save changes only after verified backup and checkpoint preparation. **B** returns one level at
   a time; at the SD root it returns to the walker.

5. Walk with the Pokémon and gain some steps, Watts or rewards. Choose
   **Connect → Return → Local Save**. Select the same
   game save, review the rewards, then confirm. **B** cancels before
   writeback. Reopen that save from TWiLight Menu++ to inspect it.
6. If power or storage interrupts a transfer, do not open that game save
   until OpenWalker has resumed. Keep the save and backups intact; choose
   **Send to Walker** or **Transfer Recovery** after closing the game to explicitly
   resume the pending operation.

The verified original is archived under this installation's `backup` folder.
The local transfer journal preserves the save identity and snapshots, and
checks for a prior successful commit before retrying. Cartridge/flashcart
access is not included. The walker-only `DEMO=0` build omits local save access.

## Walker startup

The normal native app opens an unregistered empty walker on a fresh install.
Steps and settings persist independently of any linked stroll. Opening the
app never creates a demo Pokémon or grants unlinked route rewards. Old
prototype demo files and genuine imported sessions are left intact; an old
demo no longer appears as the active walker, including the oldest session
format that omitted route artwork. Old demo settings migrate to idle without
carrying over test rewards. Choose a lower-screen card using Up/Down and Y or touch. Import Asset Pack opens the ZIP browser; Walker Case changes the shell. Left/Right and A operate the upper walker.

## Wireless departure/return test (3DS host, Android walker)

With the signed Android Wi-Fi-enabled test build and the 3DS CIA/3DSX,
use an English raw HGSS save with a `.sav` or numbered `.sav` extension.
Close the game/emulator before selecting the source or confirming a write.

- In the Android walker, open Connect and receive a Pokémon from a game.
- On 3DS, choose **Send to Walker**, then select the game save, Pokémon and
  route. Choose **Options** on the review panel, select your optional
  enhancements, then Continue → **Wi-Fi**.
  Choose the receiver via discovery or enter its IP. Confirm all six
  code digits on both devices, review the incoming Pokémon on the phone,
  then explicitly commit on the 3DS. The game save remains on the 3DS.
- To return, close the game, choose **Receive Walk Results**, choose the same game save (it can move folders), then use
  the Android walker's Return to game / another device option. Confirm the
  matching pairing code. Review and confirm the journal on 3DS, then wait
  for Android to verify the host's receipt before resuming gameplay.
- If Wi-Fi drops while departing, choose **Send to Walker** and
  **Resume wireless send**; reconnect the same receiving phone. You can
  select **Start new transfer** only for a proven unused draft, after
  confirming and verifying the untouched original save. Then the shared picker
  lets you choose any connection method. After an offer may have reached
  another walker, use the existing recovery path; don't replace the draft.
  If an already authorized return is interrupted, choose
  **Resume authorized return** to resume it or replay the verified receipt. The walker must retain the frozen results.
  Do not delete the app's transaction or handoff folders. Backups are kept
  in `/3ds/OpenWalker/backup` on the SD card. The 10 newest verified automatic
  backups per selected save are retained, plus backups needed for interrupted
  recovery and older backups with unknown ownership. Copy a backup out of this
  folder to keep it permanently.

## Android host, 3DS walker

Use the signed Android Wi-Fi-enabled test build. On Android, open Save & transfer
and choose **Send to Walker**; select its writable HGSS save, a Pokémon and a route.
The game save stays on Android. On the unlinked 3DS walker, choose **Connect →
Receive Pokémon → Wi-Fi**. The upper LCD stays inside its case and the lower
menu dims. Select the receiver on Android, or use the complete IP and port
shown on the 3DS. Compare all six pairing digits. Navigate the receipt and
review pages with Left/Right and A, approve the offered Pokémon, then confirm
the save write on Android. The lower menu reactivates after returning to the walker. The 3DS activates the Pokémon only after the verified departure.

When returning, close the Android emulator, choose **Receive Walk Results** in
Android Save & transfer and select the correct game save. On 3DS choose
**Connect → Return Pokémon → Send to device**. Compare the six digits, send the
results, review and confirm on Android. The 3DS retains frozen results until it
verifies the authenticated receipt. Use **Transfer Recovery** on 3DS or
**Transfer Recovery** on Android for interrupted connections. Never delete either
device's journals to resolve a pending transfer.

These are hardware test instructions, not a published production release.
For the first test of this direction, use an independent copy of the save.
The synthetic Wi-Fi diagnostic is no longer exposed in either home menu.

### 3DS-to-3DS local wireless

With two wireless-enabled OpenWalker builds, choose **Local wireless (3DS)**
in the sender's shared connection method menu and **Local wireless** on the
receiving walker LCD. Enable each console's wireless
radio, but no shared router or registered network is required. The receiver
advertises a short OpenWalker ID; choose it on the sender, compare the
six-digit code, and approve on both screens. The departure and return
journal, verified backups, and recovery rules are identical to Wi-Fi.
For initial physical validation, use a fresh unused numbered TWiLight
save copy and close the game before any write. Do not use the live
`.sav` for a test. Wi-Fi remains the option for Android or other platforms.

### Start a new stroll from a registered empty walker

An empty walker can accept another Pokémon without returning its pending
steps, Watts, items, gifts, and trainer records first. If the new departure
matches the last game save, it keeps those rewards separately and returns
them with the next stroll. Earlier steps do not give the new companion XP.
When changing saves, **Keep rewards** is the default. Return them to the
previous save, or explicitly discard them when starting the new stroll.
A cancelled or interrupted activation keeps the previous registration.
A wild Pokémon already on the walker must be returned first.

If the remote walker is lost, open **Transfer Recovery → Recover lost walker
Pokemon** on the sending 3DS. Select the current matching save with the game
closed. Recovery makes a verified backup, restores the original Pokémon
without stroll rewards, and retires that walk's return. An already authorized
return must instead be resumed. If recovery is interrupted, reselect the same
recovery entry; it will resume the exact journaled write.
