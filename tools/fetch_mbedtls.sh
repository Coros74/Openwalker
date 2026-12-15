#!/usr/bin/env bash
set -euo pipefail
# Mbed TLS 4.1.2 LTS (Nov 2026), pinned including gitlinks. No system
# version, unpinned branch, or download executed as a script.
dest="${1:?usage: fetch_mbedtls.sh DEST}"
commit=8808d31cdffb1a2c82645a531a96a0f26dd3e8c3
framework=ced31491c5ec907a6be533512f19dc1779230ac1
psa=6315e1554bc28fddeb1d8ef7646fc06a5da6aa8e
if [[ ! -e "$dest" ]]; then
    mkdir -p "$(dirname "$dest")"
    git init -q "$dest"
    git -C "$dest" remote add origin https://github.com/Mbed-TLS/mbedtls.git
    git -C "$dest" fetch --depth 1 origin "$commit"
    git -C "$dest" checkout --detach "$commit"
    git -C "$dest" submodule update --init --recursive --depth 1
fi
test "$(git -C "$dest" rev-parse HEAD)" = "$commit"
test "$(git -C "$dest/framework" rev-parse HEAD)" = "$framework"
test "$(git -C "$dest/tf-psa-crypto" rev-parse HEAD)" = "$psa"
test "$(git -C "$dest/tf-psa-crypto/framework" rev-parse HEAD)" = "$framework"
# Reject dirty source, including submodules. Build out of tree.
test -z "$(git -C "$dest" status --porcelain --untracked-files=normal --ignore-submodules=none)"
printf 'Verified Mbed TLS %s and pinned submodules\n' "$commit"
