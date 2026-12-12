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
