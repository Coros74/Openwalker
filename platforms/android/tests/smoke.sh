#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=platforms/android/app/src/main
test=platforms/android/tests
g++ -O1 -std=c++17 -Wall -Wextra -Wpedantic -shared -fPIC \
    -I"$JAVA_HOME/include" -I"$JAVA_HOME/include/linux" \
    -Icore/include -Icontent/hgss/include -Iplatforms/common -Ihost/include \
    "$src/cpp/walker_jni.cpp" "$src/cpp/save_preview_jni.cpp" host/hgss/save_preview.cpp \
    core/src/*.cpp content/hgss/src/*.cpp \
    platforms/common/local_profile.cpp -o "$tmp/libopenwalker.so"
javac -d "$tmp" "$src/java/org/openwalker/app/NativeWalker.java" "$test/AndroidSmoke.java"
javac -d "$tmp" "$src/java/org/openwalker/app/AssetArchive.java" "$test/AssetArchiveSmoke.java"
java -cp "$tmp" org.openwalker.app.AssetArchiveSmoke
javac -d "$tmp" "$src/java/org/openwalker/app/WalkerCaseStyle.java" "$test/WalkerCaseStyleSmoke.java"
java -cp "$tmp" org.openwalker.app.WalkerCaseStyleSmoke
javac -cp "$tmp" -d "$tmp" "$src/java/org/openwalker/app/SpeciesArt.java" "$test/SpeciesArtSmoke.java" "$test/EncounterArtSmoke.java"
java -cp "$tmp" org.openwalker.app.SpeciesArtSmoke
g++ -std=c++17 -Icore/include -Iplatforms/common -Icontent/hgss/include "$test/verify_profile.cpp" \
    -L"$tmp" -lopenwalker -Wl,-rpath,"$tmp" -o "$tmp/verify"
mkdir "$tmp/profile"
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.AndroidSmoke "$tmp/profile"
"$tmp/verify" "$tmp/profile" 40
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.AndroidSmoke "$tmp/profile" resume
"$tmp/verify" "$tmp/profile" 60
mkdir "$tmp/encounter-profile"
"$tmp/verify" "$tmp/encounter-profile" prepare-encounter
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.EncounterArtSmoke "$tmp/encounter-profile"
"$tmp/verify" "$tmp/encounter-profile" verify-encounter
javac -d "$tmp" "$src/java/org/openwalker/app/SavePreviewNative.java" "$test/SavePreviewSmoke.java"
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.SavePreviewSmoke
python3 tests/check_native_save_preview.py java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.SavePreviewSmoke
# org.json is built into Android. Use a pinned, test-only implementation to
# exercise exactly the UI's selection model on the ordinary host JVM.
jsonjar="$tmp/json.jar"
curl -fsSL https://repo.maven.apache.org/maven2/org/json/json/20240303/json-20240303.jar -o "$jsonjar"
echo "3cf6cd6892e32e2b4c1c39e0f52f5248a2f5b37646fdfbb79a66b46b618414ed  $jsonjar" | sha256sum -c -
javac -cp "$tmp:$jsonjar" -d "$tmp" "$src/java/org/openwalker/app/SavePickerModel.java" "$test/SavePickerModelSmoke.java"
PYTHONPATH=tests:tools python3 - "$tmp" <<'PY'
from pathlib import Path
import sys
from check_native_save_preview import cases
for name, data in cases():
    if name in ("newest", "dense-rollover-corrupt-slot-and-outgoing"):
        (Path(sys.argv[1]) / (name + ".sav")).write_bytes(data)
PY
java -Djava.library.path="$tmp" -cp "$tmp:$jsonjar" org.openwalker.app.SavePickerModelSmoke \
    "$tmp/newest.sav" "$tmp/dense-rollover-corrupt-slot-and-outgoing.sav"
