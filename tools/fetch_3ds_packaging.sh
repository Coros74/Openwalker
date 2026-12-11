#!/usr/bin/env bash
# Pinned Linux x86_64 tools from upstream release assets, no keys/ROMs.
set -euo pipefail
dest=${1:?usage: fetch_3ds_packaging.sh DESTINATION}
mkdir -p "$dest"
dest="$(cd "$dest" && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
fetch() {
    local name=$1 url=$2 sha=$3 member=$4
    curl --fail --location --silent --show-error --retry 3 "$url" -o "$tmp/$name.zip"
    printf '%s  %s\n' "$sha" "$tmp/$name.zip" | sha256sum --check -
    unzip -p "$tmp/$name.zip" "$member" > "$dest/$name"
    chmod 755 "$dest/$name"
}
fetch makerom 'https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.18.3/makerom-v0.18.3-ubuntu_x86_64.zip' \
    6f36f77946742d2b8286a92d887e845e06d430998ed4a9c4856d8ea2d4eebd6f makerom
fetch bannertool 'https://github.com/Epicpkmn11/bannertool/releases/download/v1.2.2/bannertool.zip' \
    e4259c08fe8944ebadd5f4b96f9a8603e5427338074cfc46323fbbc3410d51ed linux-x86_64/bannertool
fetch ctrtool 'https://github.com/3DSGuy/Project_CTR/releases/download/ctrtool-v1.1.1-r2/ctrtool-v1.1.1-ubuntu_x86_64.zip' \
    52eb337be4bc4e974b6eb014e81736e5a17bee0c1f9ba02c3af781fd25545633 ctrtool
