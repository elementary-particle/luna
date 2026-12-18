# Build and run Luna on desktop

The desktop build produces `luna` (the runtime) and `luna_pack` (the bundle
writer and verifier). For an APK, follow the [Android build](../android/README.md#build-the-apk).
If you only need to package files, [build the packer alone](#build-only-the-packer).

## Prepare the checkout

Run commands from the repository root. Use Git, Ninja, CMake 3.25 or newer
for the [version 6 presets](../CMakePresets.json), and a C++20 toolchain.
Set `VCPKG_ROOT` to the directory of a bootstrapped vcpkg checkout. It should
contain `scripts/buildsystems/vcpkg.cmake`. CMake installs dependencies from
[the manifest](../vcpkg.json) during configuration.

The runtime uses libcurl 7.85 or newer with TLS, zlib and asynchronous
DNS. The pinned vcpkg configuration selects Schannel on Windows and
OpenSSL on Linux. Install distribution CA certificates on Linux. The
Linux integration tests also require Python 3 and the OpenSSL CLI.

```sh
git submodule update --init --recursive
```

This checks out LuaJIT and the Blend2D and AsmJit sources. For a Skia-only
build, `git submodule update --init vendor/luajit` is sufficient.

## Linux x64

Install Clang, LLD, the LLVM tools, pkg-config and development headers for
SDL's window and audio dependencies. The [Linux workflow](../.github/workflows/linux.yml)
has the Ubuntu package list and vcpkg bootstrap commands. Replace
`$HOME/vcpkg` below with your vcpkg directory.

```sh
export VCPKG_ROOT="$HOME/vcpkg"
cmake --preset vcpkg-x64-linux
cmake --build build --target luna luna_pack
LUNA_BACKEND=blend2d ./build/luna --root test/demo --script icon_animation.lua
```

The preset uses Ninja, Release mode and the `x64-linux-clang-lto` triplet.

## Windows x64

Open **Developer PowerShell** for Visual Studio 2026 or newer with the x64
C++ tools, Windows SDK and bundled Clang installed. Set the vcpkg path to
your checkout. Use the same Visual Studio installation for vcpkg and LLVM.

```powershell
$env:VCPKG_ROOT = "C:\src\vcpkg"
$env:VCPKG_VISUAL_STUDIO_PATH = $env:VSINSTALLDIR
$env:LLVMInstallDir = Join-Path $env:VSINSTALLDIR "VC\Tools\Llvm\x64"
$env:PATH = "$env:LLVMInstallDir\bin;$env:PATH"
Get-Command clang-cl, llvm-lib, lld-link
cmake --preset vcpkg-x64-windows
cmake --build build --target luna luna_pack
$env:LUNA_BACKEND = "blend2d"
.\build\luna.exe --root test/demo --script icon_animation.lua
```

The `x64-windows-clangcl-lto` triplet needs all three LLVM tools. If discovery
fails, check the paths printed by `Get-Command`. The [Windows workflow](../.github/workflows/windows.yml)
shows how to locate the newest compatible installation with `vswhere` and
enter its x64 shell from a plain PowerShell session.

## Choose a renderer

Both backends build by default. The desktop runtime selects Skia when present.
To use Skia you need a working Vulkan driver. Select Blend2D to draw on the CPU.
A request for a missing backend fails at startup.

| Environment variable | Effect |
| --- | --- |
| `LUNA_BACKEND=skia` | Use Skia Graphite with Vulkan. |
| `LUNA_BACKEND=blend2d` | Use Blend2D with SDL presentation. `blend2d_cpu` is an alias. |
| `LUNA_BLEND2D_THREAD_COUNT=4` | Request four Blend2D threads. The default `0` draws synchronously. |

To leave out a backend, set `-DLUNA_BACKEND_SKIA=OFF` or
`-DLUNA_BACKEND_BLEND2D=OFF` at configure time. Keep at least one for the app.
The vcpkg manifest may still install packages for a disabled backend.

```sh
cmake --preset vcpkg-x64-linux -B build/cpu -DLUNA_BACKEND_SKIA=OFF
cmake --build build/cpu --target luna
./build/cpu/luna --root test/demo --script icon_animation.lua
```

All desktop presets default to `build/`. Use separate `-B` directories for
different toolchains, triplets and [sanitizer builds](testing.md#sanitizers).
CMake remembers compiler paths and options in each directory.

## Launch options

| Argument | Interpretation |
| --- | --- |
| `-r`, `--root` | Host directory or bundle path. Defaults to the current directory. |
| `-s`, `--script` | Path **inside** the game. Overrides the manifest entry, which defaults to `main.lua`. |
| `--game-id` | Override the [storage ID](game-archive.md#gamejson) for this run. Useful for testing clean saves. |

For example, to start `test/demo/filters.lua`, use `--root test/demo --script filters.lua`.
Passing `--script test/demo/filters.lua` with that root would make Luna look
for `test/demo/test/demo/filters.lua`. Run `./build/luna --help` for the command syntax.

## Build only the packer

This configuration needs CMake 3.20+, C/C++ compilers with C++20 support and
LZ4 development files. It skips the app, tests, LuaJIT and graphics libraries.

```sh
cmake -S . -B build/pack -DLUNA_BUILD_APP=OFF -DBUILD_TESTING=OFF
cmake --build build/pack --target luna_pack
```

Continue with the [first game](../README.md#make-a-game), [packaging guide](game-archive.md)
or [regression tests](testing.md).
