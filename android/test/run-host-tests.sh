#!/usr/bin/env bash
set -euo pipefail
android_root=$(cd "$(dirname "$0")/.." && pwd)
repo_root=$(dirname "$android_root")
python3 "$android_root/test/aaudio_resume.py"
python3 "$android_root/test/event_wait.py"
mkdir -p "$android_root/build"
test_build=$(mktemp -d "$android_root/build/host-tests.XXXXXX")
trap 'rm -rf "$test_build"' EXIT
javac -d "$test_build" "$android_root/app/src/main/java/org/luna/runtime/BundleIndex.java" "$android_root/app/src/main/java/org/luna/runtime/ExternalGames.java" "$android_root/test/ExternalGamesTest.java"
mkdir -p "$test_build/resources"
echo resource > "$test_build/resources/resource.txt"
"${LUNA_PACK:-$repo_root/build/luna_pack}" create "$test_build/resources" "$test_build/resources.luna"
java -cp "$test_build" org.luna.runtime.ExternalGamesTest "$android_root/app/src/main/assets/demo.luna" "$test_build/resources.luna"
cmake -S "$android_root/test" -B "$test_build"
cmake --build "$test_build" --target package-fd-test
"$test_build/package-fd-test" "$android_root/app/src/main/assets/demo.luna"
echo 'Descriptor mmap and stream tests passed'
