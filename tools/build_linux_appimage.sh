#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
    echo "Usage: bash tools/build_linux_appimage.sh PATH_TO_OPENWALKER OUTPUT_DIRECTORY" >&2
    exit 2
fi

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
exe="$(realpath "$1")"
test -x "$exe"
mkdir -p "$2"
destination="$(cd "$2" && pwd)"
test "$(uname -m)" = x86_64
work="$(mktemp -d)"
trap 'rm -rf -- "$work"' EXIT
cd "$work"

# The tested AnyLinux recipe pins its helpers (sharun and appimagetool)
# and checks their content hashes before using them.
commit=caaa7f9fea6d79c07812c6a9ff0155ce1120a848
sha=df955ea266e8a040d59683b3d0fe5efccb25065281e2deb45743b9ddcdfe3a06
curl --fail --silent --show-error --location --retry 3 \
    "https://raw.githubusercontent.com/pkgforge-dev/Anylinux-AppImages/$commit/useful-tools/quick-sharun.sh" \
    -o quick-sharun
echo "$sha  quick-sharun" | sha256sum -c -
chmod +x quick-sharun

export APPDIR="$work/AppDir"
export OUTPATH="$work/out" OUTNAME=OpenWalker-x86_64.AppImage MAIN_BIN=OpenWalker
export ICON="$repo/platforms/desktop/linux/openwalker.svg"
export DESKTOP="$repo/platforms/desktop/linux/openwalker.desktop"
export STRACE_MODE=0 DEPLOY_SDL=1 DEPLOY_GLIBC=1
export APPIMAGE_EXTRACT_AND_RUN=1
desktop-file-validate "$DESKTOP"
mkdir -p "$APPDIR" "$OUTPATH" "$work/bin"
install -m755 "$exe" "$work/bin/OpenWalker"
./quick-sharun "$work/bin/OpenWalker"
install -Dm644 "$repo/LICENSE" "$APPDIR/share/licenses/OpenWalker/LICENSE"
./quick-sharun --make-appimage

install -m755 "$OUTPATH/$OUTNAME" "$destination/$OUTNAME"
(cd "$destination" && sha256sum "$OUTNAME" > SHA256SUMS)
