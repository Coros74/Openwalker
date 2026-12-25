# HGSS 1.0 hardware checklist

Use the same test build on each end and an expendable copy of an English
HeartGold or SoulSilver save. Keep the game or emulator closed whenever
OpenWalker writes the file. Keep any important save separate from the test.
Never clear app data to get past an interrupted transfer.

- [ ] **Interrupted send.** Interrupt before committing, then reopen the send
  action. Resume with the same walker. If Android offers **Start new transfer**
  for an unused draft, verify it can start over with the original save
  unchanged. On Android, **Send to Walker** opens the shared picker, then
  **Local (this device)**, **Wi-Fi** or **Bluetooth**. Back out before
  selecting a connection method; no draft exists. Choose Wi-Fi, back out
  before connecting, then reopen Send to Walker. Verify the pending notice,
  **Resume wireless send**, and **Start new transfer**. Start over and choose
  Local; verify the untouched original and successful local round-trip.
  Repeat the same method-selection and safe restart flow on 3DS. Older or
  exposed drafts without unused-draft proof must offer recovery rather than a
  new departure. Don't try to discard a departure that already reached a receiver or committed.
- [ ] **Android Bluetooth LE.** Use two phones with Bluetooth on and Wi-Fi
  off. Send a Pokémon, record steps, then return it over Bluetooth. Reopen
  the test save and confirm the companion and rewards are present once.
  Then choose **Trainer Exchange → Bluetooth** on both phones, pick each
  other and verify the matching six digits. With no other phone searching,
  confirm the empty screen offers **Retry, Quit, Manual** (center opens it
  early). Repeat with **Manual → Host** on one phone and **Manual → Join**
  on the other.
- [ ] **Android long walk.** Start walking, and use the phone normally with
  the screen off or folded. If notifications are allowed, verify the walking
  notification uses a recognizable walker silhouette (screen and three buttons).
  Before reopening the app later, check that the notification is still present,
  or, if hidden, check **Active apps** in Android's expanded Quick Settings.
  Do not tap the system Active apps Stop button. Then check the app's walking
  state and step count. After observing the result, if the walking notification
  is visible, tap its own **Stop** action and confirm tracking stays stopped.
  An Android process restart
  can resume tracking and apply the hardware counter's available delta once.
  Force Stop, a reboot, or steps the sensor did not record are not recoverable
  by this feature; don't use Force Stop as the restart test.
- [ ] **3DS local wireless.** Use two consoles and select **Local Wireless**
  instead of Wi-Fi on both. Without a router, send a Pokémon and return it.
  On the 3DS walker, verify the Receive Pokémon connection type, pairing
  code and paged offer stay on the upper LCD, while the lower menu dims and
  reactivates on cancellation or completion. Confirm the updated test save
  opens in the game.
- [ ] **Desktop.** On Windows and Linux, use **Game Saves** to send to the
  phone over Wi-Fi and return to the test save. On Android, open **Connect →
  Receive Pokémon**: only the LCD should change; the walker case and three
  buttons must stay still and the lower utility buttons should dim. Cancel
  once, verify the original walker and buttons return, then retry and accept
  the matching code and Pokémon entirely on the LCD. Open the returned save
  in-game (not from an old emulator save state). On Linux, launch the packaged
  AppImage rather than a loose binary. Steam Deck users can start in Desktop
  Mode. See [AppImage instructions](desktop-host.md#linux-appimage).
- [ ] **Trainer Exchange.** Use two different trainer saves. On the walker
  LCD choose **Connect → Trainer Exchange → Wi-Fi** on both devices, then
  pick each other's trainer name. Verify that picking on one device alone
  doesn't start pairing, that the same six digits remain visible after the
  first confirmation, and that both devices stay on the LCD throughout.
  Confirm the encounter and check gifts, then return a stroll and verify the
  other trainer appears in the Viridian Trainer House. Try again the same day
  and check that no duplicate gift appears. On 3DS Local Wireless, use **Find trainer** opposite **Wait for trainer**; both still
  approve on their walker LCDs.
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
