#!/usr/bin/env bash
set -euo pipefail
android_root=$(cd "$(dirname "$0")/.." && pwd)
repo_root=$(dirname "$android_root")
python3 "$android_root/test/aaudio_resume.py"
test_build="$android_root/build/host-tests"
mkdir -p "$test_build"
javac -d "$test_build" "$android_root/app/src/main/java/org/luna/runtime/ExternalGames.java" "$android_root/test/ExternalGamesTest.java"
java -cp "$test_build" org.luna.runtime.ExternalGamesTest
cc -c "$android_root/deps/lz4/lib/lz4.c" -o "$test_build/lz4.o"
c++ -std=c++20 -I"$repo_root/src" -I"$android_root/native" -I"$android_root/deps/lz4/lib" \
  "$android_root/test/package_fd.cpp" "$android_root/native/package_fd.cpp" \
  "$repo_root/src/file_vfs.cpp" "$repo_root/src/package_file_source.cpp" \
  "$repo_root/src/native_file_source_linux.cpp" "$test_build/lz4.o" -o "$test_build/package-fd-test"
"$test_build/package-fd-test" "$android_root/app/src/main/assets/demo.luna"
echo 'Descriptor mmap and stream tests passed'
