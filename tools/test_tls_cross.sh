#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
src="$root/build-tls-deps/mbedtls"
bash "$root/tools/fetch_mbedtls.sh" "$src"
common=(-DPWX_BUILD_DESKTOP=OFF -DPWX_BUILD_TESTS=OFF -DPWX_WITH_HGSS_DEMO=OFF
        -DPWX_BUILD_SECURE_TRANSPORT=ON "-DPWX_MBEDTLS_SOURCE=$src"
        -DCMAKE_BUILD_TYPE=Release -DPython3_EXECUTABLE=/usr/bin/python3)
case "${1:-}" in
    3ds)
        : "${DEVKITPRO:?}"
        DEVKITARM="${DEVKITARM:-$DEVKITPRO/devkitARM}"
        flags="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -mword-relocations -ffunction-sections -fdata-sections -D__3DS__ -I$DEVKITPRO/libctru/include"
        cmake -S "$root" -B "$root/build-tls-3ds" "${common[@]}" \
            -DPWX_TLS_3DS=ON -DCMAKE_SYSTEM_NAME=Generic -DCMAKE_SYSTEM_PROCESSOR=arm \
            -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
            "-DCMAKE_C_COMPILER=$DEVKITARM/bin/arm-none-eabi-gcc" \
            "-DCMAKE_CXX_COMPILER=$DEVKITARM/bin/arm-none-eabi-g++" \
            "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags -fno-exceptions -fno-rtti" \
            "-DCMAKE_EXE_LINKER_FLAGS=-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -L$DEVKITPRO/libctru/lib"
        cmake --build "$root/build-tls-3ds" --target pwx_tls_link_probe --parallel 4
        ;;
    android)
        : "${ANDROID_HOME:?}"
        ndk="$ANDROID_HOME/ndk/27.0.12077973"
        cmake="$ANDROID_HOME/cmake/3.22.1/bin/cmake"
        for abi in arm64-v8a x86_64; do
            out="$root/build-tls-android-$abi"
            "$cmake" -S "$root" -B "$out" "${common[@]}" \
                "-DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake" \
                "-DANDROID_ABI=$abi" -DANDROID_PLATFORM=android-26 \
                -DCMAKE_POSITION_INDEPENDENT_CODE=ON
            "$cmake" --build "$out" --target pwx_tls_link_probe --parallel 4
        done
        ;;
    *) echo "Usage: $0 3ds|android" >&2; exit 2;;
esac
