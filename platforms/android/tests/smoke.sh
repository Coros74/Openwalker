#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src=platforms/android/app/src/main
test=platforms/android/tests
g++ -O1 -std=c++17 -Wall -Wextra -Wpedantic -shared -fPIC \
    -I"$JAVA_HOME/include" -I"$JAVA_HOME/include/linux" \
    -Icore/include -Icontent/hgss/include -Iplatforms/common \
    "$src/cpp/walker_jni.cpp" core/src/*.cpp content/hgss/src/*.cpp \
    platforms/common/local_profile.cpp -o "$tmp/libopenwalker.so"
javac -d "$tmp" "$src/java/org/openwalker/app/NativeWalker.java" "$test/AndroidSmoke.java"
javac -d "$tmp" "$src/java/org/openwalker/app/AssetArchive.java" "$test/AssetArchiveSmoke.java"
java -cp "$tmp" org.openwalker.app.AssetArchiveSmoke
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
