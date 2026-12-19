# HGSS 1.0 hardware checklist

Use the same test build on each end and an expendable copy of an English
HeartGold or SoulSilver save. Keep the game or emulator closed whenever
OpenWalker writes the file. Keep any important save separate from the test.
Never clear app data to get past an interrupted transfer.

- [ ] **Interrupted send.** Interrupt before committing, then reopen the send
  action. Resume with the same walker. If Android offers **Start new transfer**
  for an unused draft, verify it can start over with the original save
  unchanged. Don't try to restart a departure that already committed.
- [ ] **Android Bluetooth LE.** Use two phones with Bluetooth on and Wi-Fi
  off. Send a Pokémon, record steps, then return it over Bluetooth. Reopen
  the test save and confirm the companion and rewards are present once.
- [ ] **3DS local wireless.** Use two consoles and select **Local Wireless**
  instead of Wi-Fi on both. Without a router, send a Pokémon and return it.
  Confirm the updated test save opens in the game.
- [ ] **Desktop.** On Windows and Linux, use **Game Saves** to send to the
  phone over Wi-Fi and return to the test save. On Linux, launch the packaged
  AppImage rather than a loose binary. Steam Deck users can start in Desktop
  Mode. See [AppImage instructions](desktop-host.md#linux-appimage).
- [ ] **Trainer Exchange.** Use two different trainer saves. Check the pairing
  codes and confirm the exchange, then check gifts and bring a stroll back.
  Verify the other trainer is available in the Viridian Trainer House.
- [ ] **Lost walker (test last).** Use a spare receiver or a disposable
  walker profile. The abandoned walk stays on that receiver. Send one
  Pokémon, let the departure finish, and take the receiver offline. If
  practical, reopen the test save and make one unrelated in-game change.
  Save and close the game. On Android, choose **Send to Walker → Recover lost
  walker Pokémon**; on desktop choose **Game Saves → Recover Pokémon**; on
  3DS choose **Transfer Recovery → Recover lost walker Pokemon**. Select the
  matching current save and confirm. Check that the original Pokémon is
  back exactly once with no walk rewards and the unrelated change remains.
  Reconnect the old walker and check that its results are rejected.

A signed Android test APK comes from the manually run
[Android signing workflow](https://github.com/Coros74/Openwalker/actions/workflows/android-release.yml)
on `main`. Wireless is included automatically. Install over a build signed
with the same key to retain test data. This workflow does not publish a release.
