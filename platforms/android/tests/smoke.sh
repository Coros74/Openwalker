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
    "$src/cpp/walker_jni.cpp" "$src/cpp/save_preview_jni.cpp" "$src/cpp/save_transaction_jni.cpp" host/hgss/save_preview.cpp \
    core/src/*.cpp content/hgss/src/*.cpp \
    platforms/common/local_profile.cpp platforms/3ds/native_startup.cpp -o "$tmp/libopenwalker.so"
javac -d "$tmp" "$src/java/org/openwalker/app/NativeWalker.java" "$test/AndroidSmoke.java"
javac -d "$tmp" "$src/java/org/openwalker/app/AssetArchive.java" "$test/AssetArchiveSmoke.java"
java -cp "$tmp" org.openwalker.app.AssetArchiveSmoke
javac -d "$tmp" "$src/java/org/openwalker/app/BlePipe.java" "$test/BlePipeSmoke.java"
java -cp "$tmp" org.openwalker.app.BlePipeSmoke
javac --release 8 -d "$tmp" "$src/java/org/openwalker/app/TrainerDiscovery.java" "$test/TrainerDiscoverySmoke.java"
java -cp "$tmp" org.openwalker.app.TrainerDiscoverySmoke
javac --release 8 -d "$tmp" "$src/java/org/openwalker/app/ReceivePages.java" "$test/ReceivePagesSmoke.java"
java -cp "$tmp" org.openwalker.app.ReceivePagesSmoke
javac -d "$tmp" "$src/java/org/openwalker/app/WalkerCaseStyle.java" "$test/WalkerCaseStyleSmoke.java"
java -cp "$tmp" org.openwalker.app.WalkerCaseStyleSmoke
javac -d "$tmp" "$src/java/org/openwalker/app/WalkLifecycle.java" "$test/WalkLifecycleSmoke.java"
java -cp "$tmp" org.openwalker.app.WalkLifecycleSmoke
javac -d "$tmp" "$src/java/org/openwalker/app/StepTrackingRestart.java" "$test/StepTrackingRestartSmoke.java"
java -cp "$tmp" org.openwalker.app.StepTrackingRestartSmoke
javac -d "$tmp" "$src/java/org/openwalker/app/PickerChime.java" "$test/PickerChimeSmoke.java"
java -cp "$tmp" org.openwalker.app.PickerChimeSmoke
javac -d "$tmp" "$src/java/org/openwalker/app/WaveLoop.java" "$test/WaveLoopSmoke.java"
java -cp "$tmp" org.openwalker.app.WaveLoopSmoke
javac -cp "$tmp" -d "$tmp" "$src/java/org/openwalker/app/SpeciesArt.java" "$test/SpeciesArtSmoke.java" "$test/EncounterArtSmoke.java"
java -cp "$tmp" org.openwalker.app.SpeciesArtSmoke
g++ -std=c++17 -Icore/include -Iplatforms/common -Icontent/hgss/include "$test/verify_profile.cpp" \
    -L"$tmp" -lopenwalker -Wl,-rpath,"$tmp" -o "$tmp/verify"
mkdir "$tmp/profile"
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.AndroidSmoke "$tmp/profile"
"$tmp/verify" "$tmp/profile" verify-idle
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.AndroidSmoke "$tmp/profile" resume
"$tmp/verify" "$tmp/profile" verify-idle
mkdir "$tmp/legacy-profile" "$tmp/changed-cache"
"$tmp/verify" "$tmp/legacy-profile" prepare-legacy
"$tmp/verify" "$tmp/changed-cache" prepare-legacy
printf ' ' >> "$tmp/changed-cache/walker.session.json"
cp "$tmp/legacy-profile/walker.session.json" "$tmp/legacy.before"
cp "$tmp/changed-cache/walker.session.json" "$tmp/changed.before"
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.AndroidSmoke "$tmp/legacy-profile" resume
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.AndroidSmoke "$tmp/changed-cache" reject
"$tmp/verify" "$tmp/legacy-profile" verify-idle
cmp "$tmp/legacy.before" "$tmp/legacy-profile/walker.session.json"
cmp "$tmp/changed.before" "$tmp/changed-cache/walker.session.json"
javac -d "$tmp" "$src/java/org/openwalker/app/SavePreviewNative.java" "$test/SavePreviewSmoke.java"
java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.SavePreviewSmoke
python3 tests/check_native_save_preview.py java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.SavePreviewSmoke
# org.json is built into Android. Use a pinned, test-only implementation to
# exercise exactly the UI's selection model on the ordinary host JVM.
jsonjar="$tmp/json.jar"
# Maven Central occasionally rate-limits shared CI runners. Try its
# alternate endpoint and Google's Central mirror, but accept only the
# exact pinned bytes regardless of which endpoint is available.
jsonpath=org/json/json/20240303/json-20240303.jar
jsonsha=3cf6cd6892e32e2b4c1c39e0f52f5248a2f5b37646fdfbb79a66b46b618414ed
for mirror in https://repo.maven.apache.org/maven2 https://repo1.maven.org/maven2 https://maven-central.storage-download.googleapis.com/maven2; do
    rm -f "$jsonjar"
    if curl -fsSL --retry 2 --retry-delay 2 --retry-max-time 45 --connect-timeout 10 --max-time 30 "$mirror/$jsonpath" -o "$jsonjar" &&
        echo "$jsonsha  $jsonjar" | sha256sum -c -; then
        break
    fi
    rm -f "$jsonjar"
done
# Fail closed if all download endpoints failed or returned different bytes.
echo "$jsonsha  $jsonjar" | sha256sum -c -
javac -cp "$tmp:$jsonjar" -d "$tmp" "$src/java/org/openwalker/app/SavePickerModel.java" "$test/SavePickerModelSmoke.java"
javac -cp "$tmp:$jsonjar" -d "$tmp" "$src/java/org/openwalker/app/RouteDescriptions.java" "$test/RouteDescriptionsSmoke.java"
java -cp "$tmp:$jsonjar" org.openwalker.app.RouteDescriptionsSmoke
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
javac -cp "$tmp" -d "$tmp" "$test/WalkerLaunchSmoke.java"
mkdir "$tmp/launch-demo" "$tmp/launch-bound" "$tmp/launch-bad"
python3 - "$tmp" <<'FIXTURE'
import json
from pathlib import Path
import sys
session = json.loads(Path("examples/custom-session.json").read_text())
session["transfer"] = {"schema": 1, "walk_id": "0123456789abcdef"*2,
                       "departure_sha256": "0123456789abcdef"*4}
(Path(sys.argv[1]) / "launch-bound/incoming-session.json").write_text(json.dumps(session))
FIXTURE
launch() {
    java -Djava.library.path="$tmp" -cp "$tmp" org.openwalker.app.WalkerLaunchSmoke "$tmp/launch-$1" "$2"
}
launch demo fresh
launch demo demo
launch bound bound
launch bound bound
launch bad bad
echo "Android launch policy passed: idle Save Manager access, active walk resume, and protected damaged profile."

# Device-local image plan and actual native bound profile activation/restart.
javac -cp "$tmp:$jsonjar" -d "$tmp" "$src/java/org/openwalker/app/LocalImagePlan.java" "$src/java/org/openwalker/app/LocalBackupStore.java" "$src/java/org/openwalker/app/NativeSaveTransaction.java" "$test/LocalImagePlanSmoke.java" "$test/LocalBackupStoreSmoke.java" "$test/NativeLocalWalkSmoke.java"
java -cp "$tmp" org.openwalker.app.LocalImagePlanSmoke
java -cp "$tmp" org.openwalker.app.LocalBackupStoreSmoke
mkdir "$tmp/local-walk-fixture"
java -Djava.library.path="$tmp" -cp "$tmp:$jsonjar" org.openwalker.app.NativeLocalWalkSmoke "$tmp/local-walk-fixture" depart "$tmp/newest.sav"
cp -a "$tmp/local-walk-fixture" "$tmp/sticky-walk-fixture"
for mode in sticky sticky-again; do
    java -Djava.library.path="$tmp" -cp "$tmp:$jsonjar" org.openwalker.app.NativeLocalWalkSmoke "$tmp/sticky-walk-fixture" "$mode"
done
java -Djava.library.path="$tmp" -cp "$tmp:$jsonjar" org.openwalker.app.NativeLocalWalkSmoke "$tmp/local-walk-fixture" return "$tmp/newest.sav"

# Exercise the real Java registration/SAF journal decisions with a disposable
# provider adapter, never a phone or a personal game save.
javac -cp "$tmp:$jsonjar" -d "$tmp" $(find "$test/registered-journal-stubs" -name '*.java') \
    "$src/java/org/openwalker/app/LocalWalkJournal.java" "$src/java/org/openwalker/app/RegisteredReturnJournal.java" \
    "$test/RegisteredReturnJournalSmoke.java"
java -Djava.library.path="$tmp" -cp "$tmp:$jsonjar" org.openwalker.app.RegisteredReturnJournalSmoke "$tmp/registered-journal-fixture" "$tmp/newest.sav"
