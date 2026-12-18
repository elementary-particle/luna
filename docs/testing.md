# Test Luna

After [configuring a desktop build](building.md), run these commands from
the repository root. Rebuild after editing native sources. CTest runs the
binaries already on disk.

```sh
cmake --build build --target luna_tests
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```

The default desktop suites use repository fixtures and disposable storage.
They can run without a display, GPU, game checkout or Android SDK. For
on-device checks see [Android validation](../android/README.md#test-the-android-build).

The Linux integration suite uses Python 3 and the OpenSSL command-line
tool for [HTTP tests](../test/integration/http_server.py). They bind only
to loopback, disable proxy use for the child process and generate a temporary
TLS certificate. Run `ctest --test-dir build -R '^luna_engine_http$' -V`
to check TLS, gzip, size limits, cancellation and shutdown in isolation.

## Choose a suite

| CTest label | Build target | Use it for | Availability |
| --- | --- | --- | --- |
| `behavior` | `luna_behavior_tests` | Input, storage, archive validation, jobs, scheduler, futures, display timing and geometry | No renderer required |
| `rendering` | `luna_rendering_tests` | Masks, layer coordinates, paragraph metrics and filters | Blend2D for its regressions, both backends for comparisons |
| `integration` | `luna_integration_tests` | Frame acquisition and Lua programs using the real engine | Linux app with Blend2D and SDL dummy drivers |
| `fuzz` | `luna_fuzz_tests` | Seeded pixel comparisons | Both renderers and [explicit enrollment](#pixel-comparisons-and-benchmarks) |

List registered cases with `ctest --test-dir build -N`. Run a label with
`-L` or a test name with `-R`. For example, after changing touch handling,
run the host and translation regressions together.

```sh
cmake --build build --target luna_behavior_tests
ctest --test-dir build -R '^luna_(sdl_host|input_system)_test$' --output-on-failure --no-tests=error
ctest --test-dir build -L '^behavior$' --output-on-failure --no-tests=error
```

`BUILD_TESTING=OFF` removes desktop tests and manual tools.
`LUNA_BUILD_RENDERING_TESTS` and `LUNA_BUILD_INTEGRATION_TESTS` control
their respective suites. Check the configure output for skipped suites.
For a small native build on Linux, use a separate build directory.

```sh
cmake --preset vcpkg-x64-linux -B build/behavior \
  -DLUNA_BUILD_APP=OFF -DLUNA_BACKEND_SKIA=OFF -DLUNA_BACKEND_BLEND2D=OFF \
  -DLUNA_BUILD_RENDERING_TESTS=OFF -DLUNA_BUILD_INTEGRATION_TESTS=OFF
cmake --build build/behavior --target luna_behavior_tests
ctest --test-dir build/behavior -L '^behavior$' --output-on-failure --no-tests=error
```

The vcpkg manifest can still install graphics packages. Windows uses its own
native file-source tests and skips Linux engine scenarios.

## Diagnose a failure

1. Save the original logs before rerunning. CTest records the last run in
   `build/Testing/Temporary/LastTest.log`. Each case owns
   `build/test-work/<test-name>/`.
2. For engine cases, look inside that directory's `game/` for `stdout.log`,
   `stderr.log`, the copied script, fixtures and isolated `data/`. The
   [runner](../test/integration/run_engine.cmake) recreates this directory
   on every run. Avoid simultaneous CTest processes against the same tree.
3. Rebuild the relevant suite and repeat one case with verbose output.

```sh
cmake --build build --target luna_integration_tests
ctest --test-dir build -R '^luna_engine_filesystem_futures$' -V --no-tests=error
```

The engine runner allows 15 seconds per process and checks the exact exit
code. Deliberate failures also check the intended diagnostic. A crash does
not satisfy an expected Lua error. For timing failures, keep the first log
and reproduce on an idle machine before changing deadlines.

[Linux](../.github/workflows/linux.yml) and [Windows](../.github/workflows/windows.yml)
CI run their enabled Release suites and reject empty inventories. Test
artifacts include JUnit, the CTest log and available engine logs. A passing
headless run leaves actual window presentation, GPU behavior and Android
lifecycle to manual checks.

## Add a regression

Choose the smallest test that can observe the behavior.

- **Native contract** — Add a case in [behavior](../test/behavior). For
  example, [scheduler tests](../test/behavior/scheduler.cpp) control elapsed
  time and signal events directly. Use [temporary directories](../test/support/temp_directory.h)
  for generated files and keep [fixtures](../test/assets) read-only.
- **Drawing** — Use [rendering](../test/rendering) for pixels, masks and
  metrics. `luna_test_render_backends` links both native drawing libraries.
  Add `luna_render_bindings` if the regression exercises Lua drawing methods.
- **Lua lifecycle** — Add `test/integration/engine/<case>.lua` and list the
  stem in [`engine_cases`](../test/integration/CMakeLists.txt). The resulting
  name is `luna_engine_<case>`. Declare intentional failures explicitly and
  check their diagnostic in the runner. Scope extra fixtures to that case.

Register new native executables beside related tests. The existing
[display clock test](../test/behavior/display_clock.cpp) uses three lines
in [the behavior build file](../test/behavior/CMakeLists.txt).

```cmake
add_executable(luna_display_clock_test display_clock.cpp)
target_link_libraries(luna_display_clock_test PRIVATE luna_scheduler)
luna_register_test(luna_display_clock_test behavior)
```

Link the relevant [production target](architecture.md#source-map). The
[registration helpers](../test/CMakeLists.txt) add suite dependencies,
working directories, labels, assertions in Release and a default 60-second
timeout. Keep required side effects outside assertions. Build and run the
affected suite, then run the full enabled inventory.

## Sanitizers

The Linux debug preset enables `LUNA_ENABLE_SANITIZERS` and uses a different
triplet. This example runs the behavior suite under ASan and UBSan.

```sh
cmake --preset vcpkg-x64-linux-debug -B build/debug
cmake --build build/debug --target luna_behavior_tests
ctest --test-dir build/debug -C Debug -L '^behavior$' --output-on-failure --no-tests=error
```

To include the engine, build `luna_tests` and remove the label filter.
Instrumentation covers Luna targets. Prebuilt dependencies can have
different sanitizer settings.

## Pixel comparisons and benchmarks

With both backends and rendering tests enabled, run the parity tool from
the build directory. Its arguments are iterations, seed and operations per
scene.

```sh
cmake --build build --target luna_render_parity
(cd build && ./luna_render_parity 100 12345 20)
```

Keep the seed, arguments and `build/parity_dumps/` images on mismatch.
Inspect both outputs to decide which behavior is correct. To include the
tool in `luna_tests` and CTest, reconfigure with
`-DLUNA_ENABLE_RENDER_PARITY_TEST=ON`. The `fuzz` label then has a 600-second
timeout. Set the option back to `OFF` for the default inventory.

```sh
cmake --build build --target luna_filters_bench luna_package_bench
./build/luna_filters_bench
./build/luna_package_bench art art.luna title.png
```

The package benchmark expects a [loose tree and its matching bundle](game-archive.md#split-resources-into-a-companion)
and a member larger than 4096 bytes. Separate first-access checksum work from
warm repeated reads. The OS file cache can affect both. The filter benchmark
measures CPU kernels including allocation, excluding uploads and composition.
Record the hardware, build and input with results. Neither tool has a CI
threshold.

## Frame pacing

Configure a Skia build with `-DLUNA_ENABLE_TRACY=ON` and capture an animated
run. Provide the target refresh period in milliseconds. This example uses
60 Hz.

```sh
python3 tools/summarize_pacing.py capture.tracy --period-ms 16.667
```

The [analysis script](../tools/summarize_pacing.py) skips five seconds
of warmup by default and writes `cpu.csv` and `summary.json` next to the
capture. Set `--exporter` to your `tracy-csvexport` binary if necessary.
Tracy frame markers follow successful presentations. `QueuePresent`
measures application submissions to Vulkan. Actual display scanout can differ.
