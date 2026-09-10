# Luna for Android

A standalone Android Studio/Gradle project using the shared Luna engine, SDL3,
LuaJIT, Blend2D, Skia/Vulkan and SDL3_mixer. The launcher runs **`.luna` game bundles only**.
Loose game directories and ZIP/7z archives are not supported by the Android UI.

The launcher supports English and Simplified Chinese, following the device
language by default. Android 13 and later also expose a per-app language choice
in system settings. Game content, filenames, and engine/provider diagnostics
retain their original language.

## Choose a renderer

Tap **Renderer** to select **Blend2D (CPU)** or **Skia (Vulkan GPU)**. The choice
is saved and applies to the next game or demo, including directly linked bundles.
Returning from the background recreates Skia’s Vulkan surface and swapchain
while keeping the game, Skia context, and loaded assets alive. The launcher also
preserves the running game when returning through the app icon.

Audio restart failures on resume are forwarded to SDL's audio-worker recovery
path by a pinned-source patch in `patches/SDL`. This wakes the worker even when
AAudio supplies no asynchronous error callback. If reopening fails, SDL's silent
device processing keeps playback and script completion waits moving. Run
`python3 android/prepare.py` after updating dependencies to apply local patches;
`python3 android/test/aaudio_resume.py` tests successful and failed recovery.

Blend2D remains the default. Skia uses the desktop Graphite backend and requires
Vulkan 1.1 or newer; select Blend2D if a device's Vulkan driver cannot run it.
Resizing waits for 75 ms of quiet, with the coalescing delay capped at 250 ms
during a continuous drag, retaining the last displayed frame between updates. Android
orientation is handled by the compositor. The swapchain uses SDL’s current
drawable dimensions so landscape drawing and touch coordinates agree even when
Vulkan reports a portrait `currentExtent`. Persistent Vulkan `SUBOPTIMAL` hints
alone do not trigger repeated rebuilds.

Native image allocations (loaded images, offscreen canvases, snapshots and
filtered outputs) contribute to incremental Lua collection at every frame boundary,
including slow and unpaced frames. This prevents small Lua wrappers from retaining
large native/GPU images until device memory is exhausted. Shared or copy-on-write
images are counted conservatively; this is allocation pressure, not a measurement
of resident GPU memory.

## Run bundles without importing

1. Put your `.luna` bundles in a folder you create on shared storage.
2. In Luna, choose **Bundle folders → Choose folder**, select that folder in
   Android's picker, and allow access.
3. Tap **Play** on a bundle marked **LINKED · DIRECT**.

Luna remembers the folder permission across restarts. **Refresh** rescans its
immediate children; returning to the launcher also refreshes. **Unlink** forgets
access without removing source bundles or saves. Selecting another folder
replaces the old link. This is a grant to access a folder, not exclusive ownership.

The runtime opens the provider's read-only file descriptor and holds it for the
whole game. The native package VFS reads/maps that same file, with no staging
copy or extraction into individual files. A local, seekable file is required.
Providers offering only a pipe or otherwise denying native access show an error;
use **Import bundle** for those providers. Keep a playing bundle in place and
unchanged until you exit the game. Bundles reduce per-file access through Android
shared storage, but this does not eliminate FUSE itself or promise a speedup for
every provider.

Folder access uses Android's [Storage Access Framework](https://developer.android.com/training/data-storage/shared/documents-files).
If access is revoked or the storage disconnects, reconnect it or choose the folder
again. The launcher keeps imported bundles available even when a linked folder
cannot be read.

## Luna's dedicated external folder

Luna also scans its app-specific external `games` directory. **Bundle folders**
shows the exact path, usually:

```text
/storage/emulated/0/Android/data/org.luna.runtime/files/games/
```

Place bundles immediately inside it and tap **Refresh**. These entries are marked
**EXTERNAL · DIRECT** and use their original native paths. No extra storage
permission is needed. Android 11+ restricts other apps' access to `Android/data`;
a computer or `adb` can be used when a file manager cannot write there:

```sh
# Open Luna once to create the directory first.
adb push game.luna /sdcard/Android/data/org.luna.runtime/files/games/
```

Uninstalling Luna removes this app-specific folder. User-selected shared folders
are not deleted. See [Android app-specific storage](https://developer.android.com/training/data-storage/app-specific).
Direct entries have no Remove button; manage their source files outside Luna.

## Imports, saves and demo

**Import bundle** makes a private copy and publishes the library entry only after
copying succeeds. **Remove** deletes only that copy. Use a stable, unique `id` in
each bundle's `game.json` to retain and separate saved progress; saves use Luna's
existing app-private storage independently of bundle location. Imported loose
directories from older versions are no longer listed; their data is not deleted
by this update.

**Try the bundled demo** runs the packaged touch demo. Touch/drag moves the square
and tapping changes its color. Android Back exits to the library. Each game runs
in a separate process so SDL gets a fresh runtime without closing the launcher.

To create a bundle with the desktop tool:

```sh
./build/luna_pack create path/to/content game.luna
./build/luna_pack verify game.luna
```

Include `game.json`, its Lua entry, fonts and other assets. The demo source is in
`android/demo/`; regenerate its checked-in bundle after changing the source:

```sh
./build/luna_pack create android/demo android/app/src/main/assets/demo.luna
```

## Build

Use Linux x86-64, JDK 17, Python 3.12+, curl, GNU make, a host C compiler and an
Android SDK. LuaJIT builds its generators with the host compiler. Other build
hosts have not been validated.

```sh
git submodule update --init --recursive
cd android
python3 prepare.py
# Set ANDROID_HOME, or set sdk.dir in local.properties.
"$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" \
  'platforms;android-36' 'build-tools;35.0.0' \
  'ndk;28.2.13676358' 'cmake;3.31.6'
# Point to a bootstrapped vcpkg checkout.
export VCPKG_ROOT=/path/to/vcpkg
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/28.2.13676358"
python3 prepare-skia.py
./gradlew :app:assembleDebug
```

Or open `android/` in Android Studio after preparing dependencies. Dependencies
are pinned by SHA-256 in `dependencies.json` and stored in ignored `deps/`. SDL's
Java and native sources come from the same release. LuaJIT, Blend2D and AsmJit use
the parent repository's submodules. Each ABI has a separate LuaJIT build copy.
Skia uses the parent's `vcpkg-ports/skia` overlay (revision
`50841da4a7b7064b3cea8a851e60ef921c87a103`) and a baseline-pinned manifest in
`skia-deps/`. `prepare-skia.py` builds static release libraries with the same NDK
and shared C++ runtime as the APK; the first build includes ICU, HarfBuzz and image
codecs and takes substantially longer than later APK builds. Use `--abi arm64-v8a`
or `--abi x86_64` to prepare just one architecture. Both are required for the default
APK. No Skia libraries from the Android OS are used.

Native code uses `CMAKE_BUILD_TYPE=Release` even inside the debug APK, including
Blend2D, Skia, SDL and the runtime. The APK keeps debug signing and Java debugging
for convenient installation, without running unoptimized native rendering code.

The APK is `app/build/outputs/apk/debug/app-debug.apk`, supporting Android 8+
(API 26), ARM64 and x86-64. Installation and logs:

```sh
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n org.luna.runtime/.LauncherActivity
adb logcat -s Luna SDL
```

For a SOCKS proxy:

```sh
export ALL_PROXY=socks5h://10.10.0.1:1080
export HTTPS_PROXY="$ALL_PROXY" HTTP_PROXY="$ALL_PROXY"
python3 prepare.py
python3 prepare-skia.py
"$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" \
  --proxy=socks --proxy_host=10.10.0.1 --proxy_port=1080 \
  'ndk;28.2.13676358' 'cmake;3.31.6'
./gradlew -DsocksProxyHost=10.10.0.1 -DsocksProxyPort=1080 :app:assembleDebug
```

## Validation and limitations

The APK builds for both ABIs. Native package regression tests and the external
bundle scanner and descriptor ownership tests pass. Run the Android host tests
from `android/` (after `prepare.py`):

```sh
./test/run-host-tests.sh
```

Skia text rendering, portrait/landscape rotation, and switching back to Blend2D
were checked on an Android 15 x86-64 emulator. Eight background/resume cycles
through recent apps and eight through the app icon retained the same game process,
including the directly linked text-rendering bundle. A desktop X11 software-Vulkan test
coalesced 200 size changes into four rebuilds and exited cleanly.

On an Android 15 x86-64 emulator, a bundle selected through the folder picker
ran directly from shared storage: `/proc/<pid>/maps` showed the original `.luna`
file mapped by the game process. The descriptor tests cover both mapping and
stream fallback after closing the original descriptor and unlinking its path.

Rendering uses either Blend2D uploaded through SDL or Skia Graphite through Vulkan.
WAV, AIFF, AU, VOC, MP3 (dr_mp3) and Vorbis (stb_vorbis) are included; Opus is not.
Android lint has existing errors in the bundled SDL Java integration (Bluetooth
permissions, API guards, receiver flags and Back handling). They have not been
globally suppressed. ARM64 hardware, older Android releases, cloud providers and
large game performance need device-specific validation.
