#!/usr/bin/env bash
# Build the dependency-free Android Activity + JNI using only the official SDK
# tools. This is the CI path; Gradle remains available for Android Studio.
set +x
set -euo pipefail
umask 077
mode=${1:-debug}
if [[ $# -gt 1 || ( "$mode" != debug && "$mode" != release ) ]]; then
    echo "Usage: build-sdk.sh [debug|release]" >&2
    exit 2
fi
cd "$(dirname "$0")/../.."
root=$PWD
src="$root/platforms/android/app/src/main"
sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:?Set ANDROID_HOME or ANDROID_SDK_ROOT}}"
tools="$sdk/build-tools/35.0.0"
jar="$sdk/platforms/android-35/android.jar"
ndk="$sdk/ndk/27.0.12077973"
cmake="$sdk/cmake/3.22.1/bin"
out="$root/platforms/android/app/build/outputs/apk/$mode"
debug_flag=()
native_flags=()
wifi_tls_source=${OPENWALKER_WIFI_TLS_SOURCE:-}
if [[ -n "$wifi_tls_source" ]]; then
    wifi_tls_source=$(cd "$wifi_tls_source" && pwd -P)
    for f in CMakeLists.txt LICENSE tf-psa-crypto/LICENSE; do
        [[ -f "$wifi_tls_source/$f" ]] || {
            echo "Wi-Fi test requires the pinned Mbed TLS checkout (tools/fetch_mbedtls.sh)." >&2
            exit 1
        }
    done
    native_flags=(-DPWX_BUILD_SECURE_TRANSPORT=ON "-DPWX_MBEDTLS_SOURCE=$wifi_tls_source")
    if [[ -n "${OPENWALKER_WIFI_PYTHON:-}" ]]; then
        native_flags+=("-DPython3_EXECUTABLE=$OPENWALKER_WIFI_PYTHON")
    fi
fi
version_name=0.1.0
if [[ "$mode" == release ]]; then
    for name in OPENWALKER_RELEASE_KEYSTORE OPENWALKER_RELEASE_STORE_PASSWORD \
                OPENWALKER_RELEASE_KEY_ALIAS OPENWALKER_RELEASE_KEY_PASSWORD OPENWALKER_RELEASE_CERT_SHA256; do
        if [[ -z "${!name:-}" ]]; then
            echo "Missing release signing setting: $name" >&2
            exit 1
        fi
    done
    expected="${OPENWALKER_RELEASE_CERT_SHA256,,}"
    [[ "$expected" =~ ^[0-9a-f]{64}$ && -f "$OPENWALKER_RELEASE_KEYSTORE" ]] || {
        echo "Invalid release signing certificate fingerprint or keystore." >&2; exit 1;
    }
    actual=$(keytool -exportcert -alias "$OPENWALKER_RELEASE_KEY_ALIAS" \
        -keystore "$OPENWALKER_RELEASE_KEYSTORE" -storepass:env OPENWALKER_RELEASE_STORE_PASSWORD |
        sha256sum | cut -d' ' -f1)
    if [[ "$actual" != "$expected" ]]; then
        echo "Release signing certificate mismatch; refusing to build." >&2; exit 1
    fi
else
    debug_flag=(--debug-mode)
    version_name=0.1.0-test
fi
if [[ "$mode" != release && -n "$wifi_tls_source" ]]; then version_name+=-wifi-test; fi
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/gen" "$work/classes" "$work/dex" "$work/package/lib"
# AGP supplies the package from namespace; aapt2 needs it in the manifest.
sed 's/<manifest xmlns:android=/<manifest package="org.openwalker.app" xmlns:android=/' \
    "$src/AndroidManifest.xml" > "$work/AndroidManifest.xml"
asset_flags=()
if [[ -n "$wifi_tls_source" ]]; then
    # The same audited permission overlay used by Gradle; no permissions in
    # the offline APK. aapt2's standalone pipeline does not merge manifests.
    permissions="$root/platforms/android/app/src/wifiTest/AndroidManifest.xml"
    awk 'NR==FNR {if(/<uses-permission/) perms=perms $0 "\n"; next}
         /<application / {printf "%s",perms} {print}' \
        "$permissions" "$work/AndroidManifest.xml" > "$work/manifest-wifi.xml"
    mv "$work/manifest-wifi.xml" "$work/AndroidManifest.xml"
    mkdir -p "$work/assets/third-party-licenses"
    cp "$wifi_tls_source/LICENSE" "$work/assets/third-party-licenses/Mbed-TLS-LICENSE.txt"
    cp "$wifi_tls_source/tf-psa-crypto/LICENSE" "$work/assets/third-party-licenses/TF-PSA-Crypto-LICENSE.txt"
    asset_flags=(-A "$work/assets")
fi
"$tools/aapt2" compile --dir "$src/res" -o "$work/resources.zip"
"$tools/aapt2" link -I "$jar" --manifest "$work/AndroidManifest.xml" \
    "${debug_flag[@]}" "${asset_flags[@]}" --java "$work/gen" --min-sdk-version 26 --target-sdk-version 35 \
    --version-code 1 --version-name "$version_name" -o "$work/resources.apk" \
    "$work/resources.zip"
# Plain Android SDK Java, no external dependencies.
find "$src/java" "$work/gen" -name '*.java' -print0 |
    xargs -0 javac --release 8 -classpath "$jar" -d "$work/classes"
jar cf "$work/classes.jar" -C "$work/classes" .
"$tools/d8" --lib "$jar" --min-api 26 --output "$work/dex" "$work/classes.jar"
cp "$work/dex/classes.dex" "$work/package/classes.dex"
# Never export signing credentials into optional third-party code generators
# (or any native build process). Signing itself remains in this script.
native_env=(env -u OPENWALKER_RELEASE_KEYSTORE -u OPENWALKER_RELEASE_STORE_PASSWORD
    -u OPENWALKER_RELEASE_KEY_ALIAS -u OPENWALKER_RELEASE_KEY_PASSWORD
    -u OPENWALKER_RELEASE_CERT_SHA256 -u OPENWALKER_RELEASE_KEYSTORE_B64)
for abi in arm64-v8a x86_64; do
    "${native_env[@]}" "$cmake/cmake" -S "$src/cpp" -B "$work/native-$abi" -G Ninja \
        -DCMAKE_MAKE_PROGRAM="$cmake/ninja" \
        -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
        -DANDROID_ABI="$abi" -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static \
        -DCMAKE_BUILD_TYPE=Release "${native_flags[@]}"
    "${native_env[@]}" "$cmake/cmake" --build "$work/native-$abi" --parallel 2
    mkdir -p "$work/package/lib/$abi"
    cp "$work/native-$abi/libopenwalker.so" "$work/package/lib/$abi/"
done
cp "$work/resources.apk" "$work/unsigned.apk"
(cd "$work/package"; zip -q -0 -r "$work/unsigned.apk" classes.dex lib/)
"$tools/zipalign" -P 16 -f 4 "$work/unsigned.apk" "$work/aligned.apk"
if [[ "$mode" == release ]]; then
    "$tools/apksigner" sign --ks "$OPENWALKER_RELEASE_KEYSTORE" \
        --ks-key-alias "$OPENWALKER_RELEASE_KEY_ALIAS" \
        --ks-pass env:OPENWALKER_RELEASE_STORE_PASSWORD \
        --key-pass env:OPENWALKER_RELEASE_KEY_PASSWORD \
        --out "$work/signed.apk" "$work/aligned.apk"
    bash "$root/platforms/android/verify-release-apk.sh" "$work/signed.apk"
else
    # Ephemeral debug key, never uploaded or used for a production release.
    keytool -genkeypair -alias androiddebugkey -keyalg RSA -keysize 2048 \
        -validity 10000 -dname "CN=Android Debug,O=Android,C=US" \
        -keystore "$work/debug.keystore" -storepass android -keypass android -noprompt
    "$tools/apksigner" sign --ks "$work/debug.keystore" --ks-pass pass:android \
        --key-pass pass:android --out "$work/signed.apk" "$work/aligned.apk"
    "$tools/apksigner" verify --verbose "$work/signed.apk"
fi
"$tools/zipalign" -c -P 16 4 "$work/signed.apk"
if [[ -n "$wifi_tls_source" ]]; then
    # Verify the notices inside the actual signed archive, not just beside it.
    unzip -p "$work/signed.apk" assets/third-party-licenses/Mbed-TLS-LICENSE.txt |
        cmp - "$wifi_tls_source/LICENSE"
    unzip -p "$work/signed.apk" assets/third-party-licenses/TF-PSA-Crypto-LICENSE.txt |
        cmp - "$wifi_tls_source/tf-psa-crypto/LICENSE"
fi
mv "$work/signed.apk" "$out/app-$mode.apk"
