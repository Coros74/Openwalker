#!/usr/bin/env bash
set +x
set -euo pipefail
sdk="${ANDROID_HOME:-${ANDROID_SDK_ROOT:?Set ANDROID_HOME or ANDROID_SDK_ROOT}}"
tools="$sdk/build-tools/35.0.0"
apk="${1:?Pass APK path}"
expected="${OPENWALKER_RELEASE_CERT_SHA256:-}"
expected="${expected,,}"
[[ "$expected" =~ ^[0-9a-f]{64}$ ]] || { echo "Missing or invalid pinned release certificate."; exit 1; }
info=$("$tools/apksigner" verify --verbose --print-certs "$apk")
mapfile -t signers < <(printf '%s\n' "$info" |
    sed -n 's/^Signer #[0-9][0-9]* certificate SHA-256 digest: //p')
if [[ "${#signers[@]}" != 1 || "${signers[0],,}" != "$expected" ]]; then
    echo "APK is not signed by the one expected release certificate." >&2; exit 1
fi
badging=$("$tools/aapt2" dump badging "$apk")
if grep -q '^application-debuggable' <<<"$badging"; then
    echo "Release APK is debuggable." >&2; exit 1
fi
if ! grep -q "^package: name='org.openwalker.app'" <<<"$badging"; then
    echo "Release APK package ID mismatch." >&2; exit 1
fi
if [[ "${2:-}" == --wireless ]]; then
    permissions=$("$tools/aapt2" dump permissions "$apk")
    for permission in INTERNET ACCESS_NETWORK_STATE BLUETOOTH_SCAN BLUETOOTH_CONNECT BLUETOOTH_ADVERTISE; do
        if ! grep -Fq "name='android.permission.$permission'" <<<"$permissions"; then
            echo "Release APK lacks wireless permission: $permission." >&2; exit 1
        fi
    done
    entries=$(unzip -Z1 "$apk")
    for entry in lib/arm64-v8a/libopenwalker.so lib/x86_64/libopenwalker.so \
        assets/third-party-licenses/Mbed-TLS-LICENSE.txt assets/third-party-licenses/TF-PSA-Crypto-LICENSE.txt; do
        if ! grep -Fxq "$entry" <<<"$entries"; then
            echo "Release APK lacks required entry: $entry." >&2; exit 1
        fi
    done
fi
echo "Verified OpenWalker release certificate SHA-256: $expected"
