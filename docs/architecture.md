# Where to change the engine

Start at the boundary where an observable result goes wrong. For example,
a missing touch can come from SDL event dispatch, input translation or a
Lua reader that already drained the queue. Each boundary has a separate
test. [Run the closest test](testing.md) before changing the main loop.

## Source map

[Desktop](../src/app/main.cpp) and [Android](../android/native/main.cpp)
construct the same [`Engine`](../src/runtime/engine.h). The CMake target
`luna_runtime` coordinates the subsystems below. Both platforms register
native sources in [`src/CMakeLists.txt`](../src/CMakeLists.txt). Internal
includes start at `src/`, for example `#include "fs/vfs.h"`.

| Change | Start in | Target |
| --- | --- | --- |
| Host files, package access, lookup order or raw cache | [`fs/`](../src/fs) | `luna_files` |
| Manifest, storage roots or Lua file operations | [`content/`](../src/content) and [JSON](../src/lua/json.cpp) | `luna_content` |
| SDL initialization, window metrics or idle wakeups | [`SdlHost`](../src/platform/sdl_host.cpp) | `luna_platform` |
| Device lifetime or coordinate conversion | [`InputSystem`](../src/input/input_system.cpp) | `luna_input` |
| Lua input fields and state queries | [`lua_input.cpp`](../src/input/lua_input.cpp) | `luna_lua_input` |
| Task lifetime, events, timers or display deadlines | [Scheduler](../src/runtime/scheduler.cpp) and [display clock](../src/runtime/display_clock.cpp) | `luna_scheduler` |
| Job execution and completion queue | [`WorkerPool`](../src/async/worker_pool.cpp) | `luna_async` |
| Lua futures, results and wakeups | [`PromiseRegistry`](../src/runtime/promise.cpp) | `luna_promises` |
| HTTP and HTTPS transfers, cancellation and Lua binding | [`HttpClient`](../src/net/http_client.cpp) and [Lua HTTP](../src/net/lua_http.cpp) | `luna_http` |
| Track playback and audio decoding | [Mixer](../src/audio/mixer.cpp) | `luna_audio` |
| Pixels, text, paths and filters | [Common types](../src/render/common), [Skia](../src/render/skia) and [Blend2D](../src/render/blend2d) | `luna_render_skia`, `luna_render_blend2d` |
| Lua drawing API and option validation | [Shared bindings](../src/render/bindings) and each backend's `lua_canvas.cpp` | `luna_render_bindings` |
| Backend selection, assets or presentation | [Renderer interface](../src/render/renderer.h) and [factory](../src/render/renderer_factory.cpp) | `luna_renderers` |

The [packer](../tools/pack/main.cpp) and [Android descriptor tests](../android/test/package_fd.cpp)
use `luna_files` directly. Keep file operations usable without Lua, SDL or
graphics. Native drawing libraries are independent of Lua and window
presentation. Each enabled backend instantiates the binding templates once.

## From launch to the first task

1. [GameStorage](../src/content/game_storage.cpp) opens a directory or
   archive, reads the original source's [manifest](../src/content/game_manifest.cpp),
   resolves declared mounts and creates writable roots. Android can pass
   [descriptor-backed sources](../android/native/package_fd.cpp) instead of paths.
2. [Engine initialization](../src/runtime/engine.cpp) selects a renderer
   before creating a window. Skia requests Vulkan window flags. The host
   initializes SDL and records the first pixel dimensions. The engine
   refreshes gamepads, starts workers and initializes rendering and audio.
3. The engine opens LuaJIT libraries, installs the [game module searcher](../src/content/lua_fs.cpp)
   and preloads `luna`. The synchronous entry file queues tasks. Skia can
   defer graphics setup until rendering starts, so a loaded script alone
   tells you little about Vulkan readiness.

## Follow one turn of the main loop

`Engine::Run` advances a single clock in seconds. Its ordering matters when
one task waits for several things.

1. Pump SDL events, service the renderer with `Poll` and advance scheduler time.
2. Publish completed jobs, expire timers, signal queued input, then signal a
   due display opportunity if presentation is active and tasks are waiting.
3. Resume ready tasks until the queue is empty. Check for an unpresented
   frame after each resume. A task failure stops dispatch and cancels siblings.
4. Flush pending graphics work. Exit when no tasks remain. Otherwise,
   `WaitForWork` arms the display clock only for active subscribers and
   finds the earlier of the next timer and display deadlines.
5. Recheck tasks, completions and input before sleeping and after any idle
   garbage collection. With no deadline the host can block for an SDL event.

Each task owns a Lua registry reference and links to every event it awaits.
`SignalEvent` removes all those links before queueing the task once. A mixer
callback may signal from another thread. The scheduler protects wait links
and the ready queue under a mutex, releases the lock, then wakes the host.
Only the main thread resumes Lua.

## Trace an input event

Polling and blocking waits feed the same SDL dispatch function. It consumes
internal worker wakeups and updates [window state](../src/platform/window.h)
before forwarding a resize. `InputSystem` translates events using those
metrics. `luna.input.poll_events()` converts the queue to Lua tables and
clears it.

Two layers keep mouse and touch independent. The host disables both SDL
emulation hints before initialization, keeping device queries accurate.
The input system drops reserved emulation IDs before queueing or waking
waiters. Preserve real simultaneous devices, including mouse ID zero.
Check [host configuration](../test/behavior/sdl_host.cpp) and
[event translation](../test/behavior/input_system.cpp) separately.

## Trace a file or asset future

| Phase | Thread | Ownership |
| --- | --- | --- |
| `AsyncJob::Invoke` | Main | Validate Lua arguments under a protected call. Capture values such as an [`AssetInput`](../src/content/asset_input.h). |
| `AsyncJob::Run` | Worker | Map or stream bytes and perform native work without touching Lua. Queue completion and wake SDL. |
| `PromiseRegistry::Drain` | Main | Call `Finish` for successful jobs, publish Lua references or a typed error, release the job and signal waiters. |

Publication precedes the signal. A stream's busy flag must be clear when
the waiting task resumes. A future retains successful objects for all
readers. Test settlement with the [promise fixture](../test/behavior/promise.cpp)
and real I/O with the [filesystem scenario](../test/integration/engine/filesystem_futures.lua).

## Trace an HTTP future

`luna.http.request` captures options under a protected Lua call. The first
request starts one thread running libcurl multi. Submissions and cancellation
wake its poll with `curl_multi_wakeup`. Only that thread operates on easy
handles. It bounds the decoded body in the write callback and posts completed
requests to a queue that wakes SDL. The engine checks this queue again before
sleeping, just like the worker queue.

`lua_http::Drain` publishes responses through `PromiseRegistry::Settle` on
the main thread. Cancellation sets a flag checked both by the network thread
and at publication, covering a response already waiting in the queue.
Shutdown wakes the poll, removes active handles and joins the thread before
releasing pending promises and Lua.

## Trace a frame

Frame acquisition pumps SDL again. This can consume a wakeup between the
normal dispatch and the idle wait, which is why the engine checks pending
work before sleeping. `AcquireFrame` has three outcomes.

| Native result | Lua result |
| --- | --- |
| `Ready` | One temporary canvas held in the registry until presentation |
| `Unavailable` | `nil` so the task can wait and retry |
| `Failed` | Lua error with the renderer's diagnostic |

[Blend2D](../src/render/blend2d/renderer.cpp) locks an SDL texture and rebuilds
it when the window revision changes. [Skia](../src/render/skia/renderer.cpp)
separates [device creation](../src/render/skia/vulkan_context.cpp),
[swapchain management](../src/render/skia/swapchain.cpp),
[Graphite submission](../src/render/skia/graphite_context.cpp) and
[GPU profiling](../src/render/skia/profiling.cpp). Android suspension can
block inside SDL's event pump. Skia observes the lifecycle event synchronously
to release its surface before that happens.

Successful presentation invalidates the Lua handle. Keep offscreen work
independent of frame acquisition. See the [frame contract](presentation.md)
and [acquisition test](../test/integration/frame_acquisition.cpp).

## Shutdown order

Stop scheduling while Lua can still release task references. Join workers
before discarding unclaimed jobs because those jobs can hold renderer or
mixer resources. Release renderer and mixer registry references, close Lua,
then tear down audio and graphics. The scheduler must outlive the final
mixer callback. Input closes gamepads before the host destroys the window
and shuts down SDL.
