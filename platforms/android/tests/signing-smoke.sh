#!/usr/bin/env bash
# Generate a throwaway fixture used only in the normal CI job. Never upload it
# or any APK signed with this identity.
set +x
set -euo pipefail
umask 077
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
unset OPENWALKER_RELEASE_KEYSTORE OPENWALKER_RELEASE_STORE_PASSWORD OPENWALKER_RELEASE_KEY_ALIAS OPENWALKER_RELEASE_KEY_PASSWORD OPENWALKER_RELEASE_CERT_SHA256
if bash platforms/android/build-sdk.sh release; then
    echo "Release without credentials unexpectedly succeeded." >&2; exit 1
fi
export OPENWALKER_RELEASE_KEYSTORE="$tmp/fixture.p12"
export OPENWALKER_RELEASE_STORE_PASSWORD
OPENWALKER_RELEASE_STORE_PASSWORD=$(openssl rand -hex 24)
export OPENWALKER_RELEASE_KEY_ALIAS=fixture
export OPENWALKER_RELEASE_KEY_PASSWORD="$OPENWALKER_RELEASE_STORE_PASSWORD"
keytool -genkeypair -storetype PKCS12 -alias fixture -keyalg RSA -keysize 2048 \
    -validity 30 -dname "CN=CI Signing Fixture" -keystore "$OPENWALKER_RELEASE_KEYSTORE" \
    -storepass:env OPENWALKER_RELEASE_STORE_PASSWORD -keypass:env OPENWALKER_RELEASE_KEY_PASSWORD -noprompt
export OPENWALKER_RELEASE_CERT_SHA256
OPENWALKER_RELEASE_CERT_SHA256=$(keytool -exportcert -alias fixture \
    -keystore "$OPENWALKER_RELEASE_KEYSTORE" -storepass:env OPENWALKER_RELEASE_STORE_PASSWORD |
    sha256sum | cut -d' ' -f1)
if OPENWALKER_RELEASE_CERT_SHA256=$(printf '%064d' 0) bash platforms/android/build-sdk.sh release; then
    echo "Wrong signer unexpectedly accepted." >&2; exit 1
fi
bash platforms/android/build-sdk.sh release
verify_flags=()
if [[ -n "${OPENWALKER_WIFI_TLS_SOURCE:-}" ]]; then verify_flags+=(--wireless); fi
bash platforms/android/verify-release-apk.sh platforms/android/app/build/outputs/apk/release/app-release.apk "${verify_flags[@]}"
# Existing debug APK must not be accepted as a release.
if bash platforms/android/verify-release-apk.sh platforms/android/app/build/outputs/apk/debug/app-debug.apk; then
    echo "Debug APK unexpectedly accepted as release." >&2; exit 1
fi
rm -f platforms/android/app/build/outputs/apk/release/app-release.apk
echo "Release signing positive and negative checks passed."
