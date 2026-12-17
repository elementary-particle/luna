# Luna on Android

The Android app opens [`.luna` game bundles](../docs/game-archive.md) on
Android 8 or newer (API 26+), on ARM64 and x86-64. To build the app from
source, skip to [Build the APK](#build-the-apk).

## Play a game

Open Luna and choose **Try the bundled demo**. Drag to move the square and
tap to change its color. Use Android **Back** to return to the library.

For your own game, choose how Luna should access its files.

| I want to… | Choose | What Luna stores |
| --- | --- | --- |
| Play from a folder I manage | **Bundle folders → Choose folder** | A remembered folder permission |
| Keep a local copy, including from a cloud provider | **Import bundle** | A private copy of the selected files |
| Deploy from my development machine | [The external games folder](#copy-a-bundle-with-adb) | Bundles in Luna's app-specific external directory |

Select **Play** on the main bundle. The launcher supports English and
Simplified Chinese. The library keeps the system bars visible. A game runs
immersively in a separate process.

### Link a folder

1. Put the main bundle and any companions together in one shared folder.
2. Choose **Bundle folders → Choose folder**, select the folder in Android's
   picker and allow access.
3. Look for **LINKED · DIRECT**. Use **Refresh** after changing files.
   Luna scans the immediate children and refreshes on return to the library.

Luna opens the original read-only file descriptors and keeps them for the
session. Leave playing files in place and unchanged. The provider must offer
seekable files. If it only supplies a pipe, use **Import bundle**.

Choosing another folder replaces the link. **Unlink** forgets access and
leaves the original files and saves in place. If access expires, reconnect
the storage and choose the folder again. Imported games remain available.

### Import a copy

Choose **Import bundle**. Select exactly one main bundle containing
`game.json` plus all its resource bundles **in the same selection**.
Use distinct filenames that match the manifest. Luna adds an entry after
copying succeeds. **Remove** deletes the imported copy and keeps the
originals and saved progress. Manage direct files in their source folder.

### Copy a bundle with adb

Open Luna once to create its games directory. **Bundle folders** displays
the exact path. After [packaging the first game](../README.md#ship-the-same-game),
run this from the repository root, adjusting the destination if necessary.

```sh
adb push hello.luna /sdcard/Android/data/org.luna.runtime/files/games/
```

Choose **Refresh** and look for **EXTERNAL · DIRECT**. Use this method when
a file manager cannot write under `Android/data`. Uninstalling the app removes
the app-specific external directory. Keep another copy of the game.

## Troubleshooting

| Symptom | Action |
| --- | --- |
| A game is missing | Put a `.luna` file directly in the scanned folder with `game.json` at the archive root. Loose directories, ZIP and 7z files are unsupported. |
| A resource bundle has no Play button | Launch the main bundle. Check the [companion names and prefixes](../docs/game-archive.md#split-resources-into-a-companion). |
| Opening a linked file fails | Check the folder grant and provider availability. Import the files together if the provider cannot offer seekable access. |
| A game fails during graphics setup | Choose **Renderer → Blend2D (CPU)** and relaunch. The default **Skia (Vulkan GPU)** requires Vulkan 1.1 or newer. The saved choice applies to the next launch, including the demo. |
| A sound fails to load | Check the file format. The Android build includes WAV, AIFF, AU, VOC, MP3 and Vorbis. Opus is disabled. |

### Save files

**Known limitation** — The launcher currently shares `files/user` and
`files/cache` across games. Different manifest IDs alone cannot prevent a
collision. Use a unique directory such as `org.example.hello/progress.json`
for each game's [saves and caches](../docs/fs-assets.md#load-and-update-a-save).
Keep a stable `id` for desktop users. Switching between linked and imported
copies leaves the writable directories unchanged.

Only run trusted games. Linking or importing controls how bundles are opened.
It does not sandbox Lua code.

## Build the APK

These steps target a Linux x86-64 build host. Install JDK 17, Python 3.12+,
Git, curl, GNU Make, a host C compiler, a bootstrapped vcpkg checkout
and the Android SDK command-line tools. Set `ANDROID_HOME` and `VCPKG_ROOT`
to your installations. Start in the repository root.

```sh
git submodule update --init --recursive
cd android
"$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" \
  'platforms;android-36' 'build-tools;35.0.0' \
  'ndk;28.2.13676358' 'cmake;3.31.6' 'platform-tools'
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/28.2.13676358"
export PATH="$ANDROID_HOME/platform-tools:$PATH"
python3 prepare.py
python3 prepare-skia.py
./gradlew :app:assembleDebug
```

[`prepare.py`](prepare.py) checks downloads against [dependencies.json](dependencies.json)
and applies the [SDL patches](patches/SDL). Rerun it after changing the
pins or patches. SDL's Java and native sources come from the same checkout.
LuaJIT, Blend2D and AsmJit use the repository submodules.

[`prepare-skia.py`](prepare-skia.py) builds static Skia dependencies under
`deps/skia-installed` using the project's vcpkg overlay. The first run also
builds codecs, ICU and HarfBuzz. You can prepare an individual ABI with
`--abi arm64-v8a` or `--abi x86_64`. The default APK needs both.

After preparing dependencies you can also open `android/` in Android Studio.
The [Gradle configuration](app/build.gradle) uses optimized Release native
code even in the debug-signed APK. For Tracy, add `-PlunaTracy=ON` to
the Gradle invocation.

Install and launch from `android/` with an attached device or emulator.

```sh
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n org.luna.runtime/.LauncherActivity
adb logcat -s Luna SDL
```

### Update the bundled demo

Edit [the demo source](demo/main.lua). From the repository root, build
[`luna_pack`](../docs/building.md#build-only-the-packer) and create a fresh
file outside the input directory. The packer refuses to overwrite the
checked-in bundle.

```sh
./build/luna_pack create android/demo build/demo-next.luna
./build/luna_pack verify build/demo-next.luna
cp build/demo-next.luna android/app/src/main/assets/demo.luna
```

Use a fresh temporary filename on subsequent runs. Rebuild the APK and
check **Try the bundled demo**.

## Test the Android build

### Host checks

Run from the repository root after preparing Android sources and configuring
a desktop build. The harness uses Python, `java`, `javac`, CMake and host
C/C++ compilers.

```sh
cmake --build build --target luna_pack
bash android/test/run-host-tests.sh
```

Set `LUNA_PACK` to the packer's absolute path for a separate build. The
[host runner](test/run-host-tests.sh) checks AAudio recovery, event queue
wakeups, Java bundle scanning and native descriptor mapping and stream
ownership. See [desktop testing](../docs/testing.md) for shared engine tests.

### Device checks

- Play the demo using both renderers. Rotate between portrait and landscape.
  Check that touches and the square agree after each change.
- Resume a running game through recent apps and the app icon. Check the
  scene, loaded assets and audio. An idle screen should redraw on return.
- Try a linked main bundle with a companion, then import both. Check that
  both launches can read the same resource. Unlink and confirm the imported
  copy still launches.

For the [event-loop check](test/event_loop/main.lua), run these commands
from the repository root. Use a fresh output filename.

```sh
./build/luna_pack create android/test/event_loop build/event-loop.luna
adb push build/event-loop.luna /sdcard/Android/data/org.luna.runtime/files/games/
```

Refresh the library, play `event-loop.luna` and leave it untouched for about
15 seconds. On a debug build, read its report.

```sh
adb shell run-as org.luna.runtime cat files/user/event-report.json
```

Check that `idle_begin` equals `idle_end`, `offscreen_pass` is true and
`complete` is true. The last field is written after animation and asynchronous
I/O finish. A partial report is an incomplete run. Inspect `adb logcat -s Luna SDL`
and `adb logcat -b crash -d` if the game exits early. Once complete, tap
once and reread the report. The square should move one step and `touches`
should increase by one, even though the script handles both touch and mouse.
To check CPU sleep separately, inspect the game process with
`adb shell top -H -b -n 3 -d 2 -p PID` during the idle interval.
