# OpenWalker Android test frontend

This is the same 96×64 C++ game as the desktop and 3DS builds. The Android
Activity draws the game's framebuffer with unfiltered scaling and translates
the three touch buttons to logical Left, Confirm and Right. Hold center to
wake the LCD. Android AudioTrack plays the original synthesized test beeps;
the same game volume and contrast settings apply.

## Install and test

Download the Android artifact from a passing Actions run, unzip, and install
the debug APK on an Android 8.0 or newer ARM64 phone (or x86-64 emulator).
Android may ask you to allow installation from the app opening the APK.
This is a sideloaded test build, not a Play Store release. CI uses its own
debug signing key, so later builds may require a separately configured stable
signing key to upgrade without uninstalling. Uninstall or clearing data loses
the app-local profile.

1. Open the game; the initial demo has **zero** steps/Watts.
2. Tap **Start walking**, allow Physical activity and optionally notifications.
   Wait for the hardware counter to activate (the first reading is the baseline).
3. Walk 20+ steps. Check the LCD step total and Watts, Dowsing and Radar.
4. Lock or fold the phone without stopping walking; walk again, then reopen.
   Android can batch sensor data, so allow several seconds for the count.
5. Test volume High → Off → High, contrast, hold-to-wake and a force-close/reopen
   of the app after stopping walking. Earned rewards and settings should persist.
6. Tap **Stop walking** or the notification's Stop action when done.

A health foreground service keeps TYPE_STEP_COUNTER registered when the game
is hidden. It does not use GPS, network access, or a wake lock. Unsupported
hardware or denied activity permission is reported; no simulated steps are
inserted. If the service is stopped/killed, tracking stops and the next start
establishes a fresh baseline, not a guessed count. Android/OEM power management
may delay or interrupt delivery; verify on your phone before relying on it.
As with the 3DS, a delayed cumulative sample is attributed to the current
local time; no historical per-hour split is invented.

Foldable screens: the Activity is resizable and its LCD scales to its
allocated area. Launching on a Samsung cover display depends on Samsung's
app launcher/allowlist settings; it is not verified here.

Profiles and cached sessions are stored privately under the app's files
directory using the shared dual-slot profile codec. No Pokémon game saves
are modified. No transport adapter or save editor is included.

## Build

Use JDK 17, Gradle 8.9, Android SDK 35, NDK 27.0.12077973 and CMake 3.22.1.
From the repository root:

```sh
gradle -p platforms/android :app:assembleDebug
```

For dependency-free CI, `bash platforms/android/build-sdk.sh` uses the same
SDK/NDK directly (aapt2, javac, d8, CMake, zipalign and apksigner) without
fetching a Gradle plugin or Maven artifacts. Both build paths use the same
source and package ID.

The APK is at `platforms/android/app/build/outputs/apk/debug/app-debug.apk`.
Native source is linked into `libopenwalker.so` from the root CMake project;
the Java code only handles Android lifecycle, sensors, touch, display and audio.

## Permanent release signing (one-time owner setup)

The repository's earlier APKs were **debug** builds signed with disposable
keys. No release signing key was committed. An existing release key or
Actions secret outside the source tree must be preserved: Android updates
require the same app ID and signing certificate.

The owner needs a local JDK (includes `keytool`), Python 3 and GitHub CLI
(`gh`) authenticated with permission to manage this repository's Actions
secrets. On Windows, Python's launcher may be `py -3`. From a fresh clone
or updated checkout of the repository:

```sh
gh auth login
git pull --ff-only
python3 platforms/android/signing.py setup
```

The script checks the repository's secret names before creating anything.
If none are present, confirm the new identity, enter a strong unique
password (hidden), and then confirm the upload. It creates the encrypted
PKCS#12 file in `~/.openwalker-signing/openwalker-release.p12`, outside
the checkout, with a 3072-bit RSA key. It uploads secrets directly through
GitHub CLI on stdin. No credential is printed or supplied as a command-line
argument. For an existing locally backed-up key and **no conflicting
repository secrets**, preserve it using:

```sh
python3 platforms/android/signing.py setup --existing --keystore /private/path/to/original.p12
```

If signing secrets already exist, the script stops before generating or
overwriting anything. Check
[repository Actions secrets](https://github.com/Coros74/Openwalker/settings/secrets/actions)
and locate the original keystore, alias and passwords. Do **not** delete an
existing key to get past the check. GitHub can list secret names but cannot
return secret values. If an upload was interrupted, keep the original local
file and add only the missing secrets through the GitHub UI using the same
key/passwords; never rotate the signing key inadvertently. If previous
secrets use different names, map the original values to the names below,
confirm the expected fingerprint and leave old secrets alone until verified.

| Actions secret | Value |
| --- | --- |
| `OPENWALKER_RELEASE_KEYSTORE_B64` | Base64 of the complete encrypted keystore file |
| `OPENWALKER_RELEASE_STORE_PASSWORD` | Original keystore password |
| `OPENWALKER_RELEASE_KEY_ALIAS` | Original private key alias |
| `OPENWALKER_RELEASE_KEY_PASSWORD` | Original private key password (same as store for new PKCS#12) |
| `OPENWALKER_RELEASE_CERT_SHA256` | Public certificate fingerprint, 64 hex digits without colons |

Use a password manager for the passwords and record the alias and public
SHA-256 fingerprint printed by the setup script. Save an offline copy of
the encrypted keystore (e.g. a second encrypted drive) and the credentials
separately. Verify the backup by building a release with it before discarding
any working copy. Never commit the keystore, paste it or its passwords into
chat, or upload it as an Actions artifact. A Base64 string is not encryption.

## CI release builds and verification

On GitHub, open Actions → **Build signed Android release APK** → Run workflow
and choose the `main` branch. This separate, manually dispatched job decodes
the encrypted keystore into a private temporary file, signs with it, checks
the APK signature and exact expected public SHA-256, checks that the package
is `org.openwalker.app` and is not debuggable, then removes the temporary
key. Missing credentials or a mismatched identity fail the build; no fallback
to the debug key. The only uploaded release artifact is the verified APK
and license notices (no secrets). This does not publish a GitHub Release.
Normal push/PR CI still produces the ordinary debug test APK without secret
access; its release-signing regression test uses an isolated disposable
fixture that is never uploaded. The signed workflow includes Wi-Fi and
Bluetooth LE automatically and checks the installed manifest and packaged
runtime notices. No wireless test checkbox is needed.

The initial debug APK uses a different key, so Android will not let a release
APK update it in place. If test progress matters, back it up before uninstall
(e.g. on a connected PC, developer options + `adb exec-out run-as
org.openwalker.app tar -cf - files` redirected to a local archive; restoration
to a non-debuggable release needs a supported app import mechanism, so do not
assume it can be restored). The cleanest path for the first release is to
start a new profile. Subsequent releases using this permanently backed-up
identity install over one another and retain data. Increase versionCode as
appropriate for published versions.

## Local release builds

Install the same pinned SDK, NDK and JDK listed above plus Gradle. The setup
helper also builds locally without placing secrets in Gradle files or shell
history:

```sh
python3 platforms/android/signing.py build
# Or use the Linux SDK-only pipeline:
python3 platforms/android/signing.py build --sdk
```

Enter the original alias and hidden passwords plus the separately recorded
public fingerprint. The Gradle release signing configuration expects
`OPENWALKER_RELEASE_KEYSTORE` (absolute file path), `OPENWALKER_RELEASE_STORE_PASSWORD`,
`OPENWALKER_RELEASE_KEY_ALIAS`, `OPENWALKER_RELEASE_KEY_PASSWORD` and
`OPENWALKER_RELEASE_CERT_SHA256` in the process environment. It verifies
the certificate before building, and the helper verifies the resulting
APK with Android's apksigner. If you run Gradle directly with those
environment values, use `gradle -p platforms/android :app:assembleRelease`.
Never put the password values into build.gradle, gradle.properties, shell
history, or source control. The ordinary `:app:assembleDebug` still works
without any signing environment variables.

### Import one asset pack

Copy the ZIP from OpenWalker Extractor to your phone. In OpenWalker, tap
**Settings (gear) → Import OpenWalker asset pack (ZIP)** and choose that ZIP.
There is no need to unpack it or restart the app. Older ZIPs with the output
inside one enclosing folder work too.

The app applies included interface icons and sound effects and keeps existing
settings for absent components. A national sprite pack can replace the
built-in Bulbasaur and current route encounter artwork when the demo is
active. It uses the exact identities of the three preselected encounter
records in the saved walk, not file numbers or a new encounter roll.
Battle, capture/inventory and joining-companion displays use matching
frames; missing species or variants fall back to the session artwork.
The demo also uses the imported background for its active course from
`route-backgrounds.json`, both on the walking screen and in Dowsing.
Previously installed ZIPs are remapped on startup without reimporting.
The full sprite pack and
optional menu WAV are used by the save preview picker, not the walker LCD.
The picker includes its own music toggle. Settings has just one asset import option;
ZIP only the desired components to update individual assets. Existing loose-file
imports remain installed. For independent resets, use **Restore default assets…**
in Settings.


### Walker case

Open **Settings (gear) → Walker case** to choose the default red-and-white
Poké Ball-inspired case or the Great Ball, Ultra Ball, or Master Ball palettes.
The setting is saved on this device. It changes only the exterior, not the LCD,
your step counter, save data, or imported artwork.


### Local save and transfer (experimental)

On launch, OpenWalker opens **Save & transfer** when no linked walk exists.
An active linked walk resumes in the walker itself; interrupted save transfers
open a protected retry screen. The **Connect** menu offers trainer exchange on the walker LCD, or **Return Pokémon → Local save / Send to device**.
For Wi-Fi trainer exchange, pick each other by trainer name, compare all six
digits, and confirm the encounter. For Bluetooth, one phone selects **Find
trainer** and the other **Wait for trainer**; both confirm on the LCD. Trainer
names are visible to nearby OpenWalker devices only during discovery.
A missing adapter never removes or clears the walk. Open **Send to Walker**,
select a writable raw 512 KiB English HGSS save using Android's file picker,
and follow the welcome and save-safety dialogue into the 18 PC boxes.
The safety dialogue explains the verified backup required at actual departure;
previewing does not create or modify saves. The importer validates both save sectors and
each record. All eligible Pokémon have their actual imported box icons
(animated), or walker-art/species-ID fallbacks. Eggs and corrupt slots
cannot be selected. Only routes already marked unlocked by HGSS can be
chosen. All 27 courses have descriptions and share eight possible native backgrounds.
A newer extracted pack can provide the original English course text; older packs
use the built-in original summaries. Review pre-walk No Sleep, uncapped XP and walking friendship options.
A native outgoing companion blocks another departure.

Browsing remains read-only, including the final connection-method menu.
Choose **Local (this device)**, **Wi-Fi**, or **Bluetooth** after reviewing
stroll options and closing the game. Local activation automatically creates a
dated backup in app-private storage, verifies it, then stages and verifies the
native outgoing image. A wireless method prepares a protected draft before
connecting; the game save is not changed until departure is approved. If you
leave before connecting, **Send to Walker** offers **Resume wireless send**
or **Start new transfer** for a provably unused draft. Starting over verifies
the source remains untouched and returns to the shared picker, where any
available connection method can be selected. A separate dated backup is made before return too.
The 10 newest verified automatic backups per selected save are retained; extras
needed for transfer recovery and older backups with unknown ownership aren't
pruned. A moved save can start a new rotation group. Exported copies are unaffected.
Use **Save backups** from settings (the hub gear or walker gear) or the pending-transfer screen
to export a verified copy. Uninstalling the app removes these private backups.
Only writable seekable local files are supported. Close the game/emulator before
the transfer. A bound local walk has its own separate persistent profile. Return
through **Connect → Return Pokémon → Local Save**. Choose the current writable
save again; a moved copy must contain the native outgoing Pokémon after
departure, not the old pre-stroll file. OpenWalker verifies the trainer,
exact Pokémon, and PC/bag capacity without changing that file. The themed
journal reviews Watts credited, level gains, caught Pokémon and items.
Choose **Keep walking** to cancel with the active session intact, or confirm
**Transfer back** to publish the verified transaction to the selected file.
An explicit success screen follows the full readback. Interrupted transfers
resume against the same destination and cannot duplicate rewards. The whole
save stays on the game device even during wireless transfers. The original Android local
round trip was verified on a physical device; the updated review workflow
should be tested using a disposable copy. Custom imported menu
music starts only after a valid save loads into the picker welcome screen, continues
through box, route and enhancement selection, and stops on return to the hub or background.
Mute it independently within the picker. Extracted PCM WAV tracks with a valid
RIFF sampler (smpl) forward loop use exact frame-aligned playback: the intro
plays once, then the marked section repeats without seeking or a silent gap.
Unmarked WAV and MP3 retain whole-file looping. Menu selections have an original, short
synthesized chime, separate from the imported music and the walker LCD's beeps. The picker has a teal striped field,
framed white box and detail panels, and blue controls inspired by the original
selection screens. The green hub and route pages use independently drawn dotted borders, framed route previews, five courses per page and red selection outlines.
No screenshot or original interface art is shipped.

### Wireless transfers in local builds

Official signed APKs include Wi-Fi and Bluetooth LE. A local build without
the pinned wireless libraries stays offline. To match the wireless release
locally, fetch the libraries and pass their absolute path to the signing
helper (or to Gradle):

```sh
bash tools/fetch_mbedtls.sh "$PWD/build-tls-deps/mbedtls"
OPENWALKER_WIFI_TLS_SOURCE="$PWD/build-tls-deps/mbedtls" \
  OPENWALKER_WIFI_PYTHON=/usr/bin/python3 python3 platforms/android/signing.py build --sdk
```

The selected Python needs Jinja2 and jsonschema for the upstream build.
The signed APK includes the Mbed TLS and TF-PSA-Crypto license notices
under `assets/third-party-licenses/`.

An empty registered walker can start a new stroll without first turning in
pending rewards. A verified same-save departure keeps those rewards for the
next return, without filling the new stroll's inventory or giving its
companion extra XP. To switch saves, return the rewards to their original
save or explicitly discard them; cancellation or failed activation does not
discard anything. For old wireless registrations without a save tag, return
the pending rewards once before starting a tagged stroll. Carryover over
wireless requires updated builds on both devices.

### Lost walker

On the phone that sent the Pokémon, choose **Send to Walker → Recover lost
walker Pokémon**, select the matching current game save, and keep the emulator
closed. After confirmation, the game save is backed up, the original Pokémon
returns without walk rewards, and the old walk cannot return later. A recovery
interrupted on this phone appears under the same Send action. An already
authorized return must be resumed instead of replaced.

