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
echo "Verified OpenWalker release certificate SHA-256: $expected"
