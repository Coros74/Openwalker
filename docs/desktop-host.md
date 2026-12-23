# Desktop Save Manager

Windows and Linux share one application. A desktop without a pedometer
can host a walk without pretending to count steps. Use `--course 0` for
the standalone simulator; **S** simulates steps in that mode. The packaged
app normally starts with an unlinked Walker. Choose **Game Saves**, press
**F1**, or press **Start** on a controller. `OpenWalker --save-manager`
opens the manager directly.

## Send from a game save

1. Choose **Send to walker**. Browse, drop, or paste the path of a raw
   English HeartGold or SoulSilver save (`.sav` or a numbered `.savN`).
   The app remembers the last folder.
2. Choose a Pokémon from the PC Box, an unlocked route, and any optional
   enhancements. Change boxes with **L/R** or **Page Up/Page Down**.
   **A/Enter** confirms; **B/Esc** goes back.
3. Close the game or emulator.
   Confirm **Prepare backup and continue**. The original game save is
   still untouched at this point.
4. On Android or 3DS, choose **Connect → Receive Pokémon → Wi-Fi**. Both
   devices must be on the same network. Pick the walker on the computer,
   or use **Enter IP address** if discovery is blocked. Confirm the
   displayed six-digit code on both devices.
5. Review and accept the offer on the walker. Finish with **Save and
   send Pokémon** on the computer to commit the save and activate the
   walker. The whole game save never leaves the computer.

## Bring a stroll back

In desktop **Game Saves**, choose **Receive from walker** and select the
matching save on the original game device. You can choose a copy at a new
path on that same device; the transfer record is local to the original host. On the walker, choose
**Connect → Return Pokémon → Another device → Wi-Fi** and connect to the
computer. Compare the six-digit code. Read the stroll journal, close the
emulator if it's still open, and approve saving. The walker does not
retire the walk until it has the verified receipt.

Use **Resume a departure** or **Resume an authorized return** for an
interrupted transfer. Keep the walk intact on the walker until it's
confirmed. An exact retry neither duplicates rewards nor authorizes a
different write. Before moving to a new game device, return the companion
and any outstanding empty-walker rewards on the old host, then copy the
current game save and backups. Verify the current save in-game before wiping
the old device. An unapproved new return needs a matching selected save;
the resume-only path will not start one.

## Recover without the other walker

Use **Game Saves → Recover Pokémon** only if the other walker is lost or can
no longer return the stroll. Choose the matching current save, close the game,
and confirm. OpenWalker backs it up, restores the original Pokémon without
walk rewards, and retires the old walk ID. It does not roll back unrelated game
progress. If recovery itself is interrupted, choose the same recovery again.
A return already authorized must be resumed instead.

## Backups and builds

A writable portable executable directory gets a `backup` folder beside
it. AppImages and installed folders that aren't writable use the app's
per-user data folder instead. OpenWalker keeps the 10 latest verified automatic
backups per selected save; older copies needed for interrupted transfers and
copies whose ownership can't be verified are kept. A save at a different path
starts its own rotation group. Copy a backup out of the app's backup directory
if you want to keep it permanently. Private journals stay under the per-user
`OpenWalker/save-manager` directory. Don't delete them to clear an
interrupted transfer. If the program crashes and the Save Manager says
it's busy, first verify that **no OpenWalker process is running**, then
remove only the empty `save-manager.lock` directory in that data folder.

### Linux AppImage

The **Linux AnyLinux AppImage** workflow produces the x86-64 desktop build
with SDL bundled, including Save Manager and Wi-Fi transfers. Download the
`OpenWalker-Linux-x86_64-AppImage` artifact, extract the artifact ZIP, then
run it from a regular folder in desktop mode:

```sh
sha256sum -c SHA256SUMS
chmod +x OpenWalker-x86_64.AppImage
./OpenWalker-x86_64.AppImage
```

If FUSE is unavailable (including on some SteamOS installations), run
`APPIMAGE_EXTRACT_AND_RUN=1 ./OpenWalker-x86_64.AppImage`. Keep the AppImage
and your backups somewhere writable on your own storage, not inside the
temporary mounted or extracted AppImage. Steam Deck users should try it in
Desktop Mode first. The package is tested in clean Ubuntu and Debian
environments; that does not imply that every distribution, display server,
or SteamOS hardware configuration has been tested.

Build from source instead with SDL2 and the pinned secure transport dependencies:

```sh
bash tools/fetch_mbedtls.sh "$PWD/mbedtls"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DPWX_BUILD_SECURE_TRANSPORT=ON -DPWX_MBEDTLS_SOURCE="$PWD/mbedtls"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The longer desktop tests exercise the controller-driven picker on a
disposable HGSS fixture and a real TCP/TLS send, moved-save return, and
receipt replay. The desktop update adds the game-save host; a real
desktop pedometer, desktop Bluetooth, and receiving a stroll **as a
desktop walker** are not part of this build.
