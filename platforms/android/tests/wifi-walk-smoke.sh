#!/usr/bin/env bash
# Execute the Android JNI transfer controller against real localhost TCP/TLS.
# Use a configured Linux CMake build with PWX_BUILD_SECURE_TRANSPORT=ON,
# and any JDK that supplies compatible JNI headers (JAVA_HOME).
set -euo pipefail
build=$(realpath "${1:?CMake build directory required}")
cd "$(dirname "$0")/../../.."
: "${JAVA_HOME:?JDK required}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
g++ -std=c++17 -DOW_WIFI_WALK=1 -Wall -Wextra -Wpedantic -Werror -pthread \
    -I"$JAVA_HOME/include" -I"$JAVA_HOME/include/linux" \
    -Itransport/include -Icore/include -Iplatforms/common -Icontent/hgss/include -Ihost/include \
    platforms/android/tests/wifi_walk_smoke.cpp platforms/3ds/native_startup.cpp \
    platforms/android/app/src/main/cpp/wifi_walk_store.cpp \
    -Wl,--start-group "$build"/libpwx_{stroll_handoff,secure_link,lan_discovery,local_profile,hgss_preview,hgss_content,core}.a \
    "$build"/mbedtls/library/libmbed{tls,x509}.a "$build"/mbedtls/tf-psa-crypto/core/libtfpsacrypto.a \
    -Wl,--end-group -o "$tmp/wifi-walk-smoke"
"$tmp/wifi-walk-smoke" "$tmp"
g++ -std=c++17 -DOW_WIFI_WALK=1 -Wall -Wextra -Wpedantic -Werror -pthread \
    -I"$JAVA_HOME/include" -I"$JAVA_HOME/include/linux" \
    -Itransport/include -Icore/include -Iplatforms/common -Ihost/include \
    platforms/android/tests/wifi_host_smoke.cpp \
    platforms/android/app/src/main/cpp/{wifi_host_jni,wifi_walk_store}.cpp \
    -Wl,--start-group "$build"/libpwx_{stroll_handoff,secure_link,lan_discovery,local_profile,hgss_preview,hgss_content,core}.a \
    "$build"/mbedtls/library/libmbed{tls,x509}.a "$build"/mbedtls/tf-psa-crypto/core/libtfpsacrypto.a \
    -Wl,--end-group -o "$tmp/wifi-host-smoke"
"$tmp/wifi-host-smoke" "$tmp"

mkdir -p "$tmp/ble"
"$tmp/wifi-host-smoke" "$tmp/ble" ble
mkdir -p "$tmp/mixed"
"$tmp/wifi-host-smoke" "$tmp/mixed" mixed
