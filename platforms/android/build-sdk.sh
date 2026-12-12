#!/usr/bin/env bash
# Build the dependency-free Android Activity + JNI using only the official SDK
# tools. This is the CI path; Gradle remains available for Android Studio.
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
src="$root/platforms/android/app/src/main"
sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:?Set ANDROID_HOME or ANDROID_SDK_ROOT}}"
tools="$sdk/build-tools/35.0.0"
jar="$sdk/platforms/android-35/android.jar"
ndk="$sdk/ndk/27.0.12077973"
cmake="$sdk/cmake/3.22.1/bin"
out="$root/platforms/android/app/build/outputs/apk/debug"
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/gen" "$work/classes" "$work/dex" "$work/package/lib"
# AGP supplies the package from namespace; aapt2 needs it in the manifest.
sed 's/<manifest xmlns:android=/<manifest package="org.openwalker.app" xmlns:android=/' \
    "$src/AndroidManifest.xml" > "$work/AndroidManifest.xml"
"$tools/aapt2" compile --dir "$src/res" -o "$work/resources.zip"
"$tools/aapt2" link -I "$jar" --manifest "$work/AndroidManifest.xml" \
    --debug-mode --java "$work/gen" --min-sdk-version 26 --target-sdk-version 35 \
    --version-code 1 --version-name 0.1.0-test -o "$work/resources.apk" \
    "$work/resources.zip"
# Plain Android SDK Java, no external dependencies.
find "$src/java" "$work/gen" -name '*.java' -print0 |
    xargs -0 javac -source 8 -target 8 -bootclasspath "$jar" -d "$work/classes"
jar cf "$work/classes.jar" -C "$work/classes" .
"$tools/d8" --lib "$jar" --min-api 26 --output "$work/dex" "$work/classes.jar"
cp "$work/dex/classes.dex" "$work/package/classes.dex"
for abi in arm64-v8a x86_64; do
    "$cmake/cmake" -S "$src/cpp" -B "$work/native-$abi" -G Ninja \
        -DCMAKE_MAKE_PROGRAM="$cmake/ninja" \
        -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static \
        -DCMAKE_BUILD_TYPE=Release
    "$cmake/cmake" --build "$work/native-$abi" --parallel 2
    mkdir -p "$work/package/lib/$abi"
    cp "$work/native-$abi/libopenwalker.so" "$work/package/lib/$abi/"
done
cp "$work/resources.apk" "$work/unsigned.apk"
(cd "$work/package"; zip -q -0 -r "$work/unsigned.apk" classes.dex lib/)
"$tools/zipalign" -P 16 -f 4 "$work/unsigned.apk" "$work/aligned.apk"
# Ephemeral debug key, never uploaded or used for a production release.
keytool -genkeypair -alias androiddebugkey -keyalg RSA -keysize 2048 \
    -validity 10000 -dname "CN=Android Debug,O=Android,C=US" \
    -keystore "$work/debug.keystore" -storepass android -keypass android -noprompt
"$tools/apksigner" sign --ks "$work/debug.keystore" --ks-pass pass:android \
    --key-pass pass:android --out "$out/app-debug.apk" "$work/aligned.apk"
"$tools/zipalign" -c -P 16 4 "$out/app-debug.apk"
"$tools/apksigner" verify --verbose "$out/app-debug.apk"
