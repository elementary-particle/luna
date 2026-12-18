# Lua tasks, events and futures

Luna executes the entry file once. Call `luna.start(fn)` to queue a task
that can wait. The main loop runs while at least one task is alive.
This complete `main.lua` prints a message after a quarter second and exits.

```lua
local luna = require("luna")

luna.start(function()
  local deadline, alarm = luna.after(0.25)
  luna.wait(alarm)
  print("Requested", deadline, "resumed", luna.now())
end)
```

For a window that stays open, see the [interactive example](../README.md#make-a-game).
In the other guides, snippets assume `local luna = require("luna")` and a
running task unless they include their own entry point.

## Find the right API

| Task | API |
| --- | --- |
| Handle input or a close request | [`luna.input` and `luna.input_event`](input.md) |
| Draw to the window or schedule animation | [`acquire_frame`, `present` and `display_event`](presentation.md) |
| Create a drawing surface, paint or path | [`make_canvas` and `window`](canvas.md) |
| Read data, save progress and load resources | [`fs`, `json` and `assets`](fs-assets.md) |
| Send HTTP or HTTPS requests | [`luna.http.request`](http.md) |
| Mix sounds and wait for playback | [`audio`](audio.md) |

## Split work into modules

For `require("ui.menu")` Luna checks preloaded modules, then the game paths
`ui/menu.lua` and `ui/menu/init.lua`. A successful require is cached by Lua.
Use the same names in loose files and [mounted bundles](game-archive.md).
The host's Lua and C module searchers are replaced. LuaJIT still opens its
standard libraries, so only load trusted scripts.

## Wait for the first event

`luna.wait(a, b, ...)` takes one or more events and returns the **one-based
index** of the event that woke this task. A task waiting on multiple events
resumes once. Use the index for the immediate reason and check any other
state you care about after waking.

```lua
local _, alarm = luna.after(2)
local reason = luna.wait(luna.input_event, alarm)
if reason == 1 then
  for _, event in ipairs(luna.input.poll_events()) do
    print(event.type)
  end
else
  print("No input for two seconds")
end
```

- `luna.now()` is elapsed time in seconds on the scheduler's clock. It advances
  between main loop turns. A busy loop reading it prevents progress.
- `luna.after(seconds)` takes a finite, nonnegative delay and returns an
  absolute deadline and a one-shot event. Pass the **second** result to
  `wait`. Zero schedules a wake on a later turn.
- `luna.input_event` stays ready while input is queued. Drain it before
  waiting again. `luna.display_event` fires only while subscribed and
  presentation is active.
- `luna.make_event()` creates an event. `event:signal()` wakes all current
  waiters. Signals carry no data and do not accumulate. Keep lasting state
  in a Lua variable. Timer events also fire only once.

## Coordinate two tasks

`start` queues a function and returns immediately. Lua tasks run cooperatively
on one thread. A signal queues the other task, which runs when control returns
to the scheduler. Here the shared value also covers a late subscriber.

```lua
local luna = require("luna")
local changed = luna.make_event()
local result

luna.start(function()
  while result == nil do luna.wait(changed) end
  print(result)
end)

luna.start(function()
  result = "Ready"
  changed:signal()
end)
```

Return from a task to finish it. When processing `quit`, arrange for other
waiting tasks to finish too. A pending background job alone cannot keep the
game running. Await important saves before the last task exits.

## Collect a future

File, asset and HTTP operations start when called. Start independent operations
before awaiting either one to let workers overlap the work.

```lua
local game = luna.fs.game
local entry = game:stat("main.lua")
local files = game:list("")
local info, err = luna.await(entry)
if not info then error(err.message) end
local contents = assert(luna.await(files))
print(info.size, #contents)
```

| Call | Pending | Finished |
| --- | --- | --- |
| `luna.await(f)` | Suspends this task | Returns the values from `f:result()` |
| `f:poll()` | `false` | `true, true` on success or `true, false` on failure |
| `f:result()` | Raises a Lua error | Returns the result values or `nil, err` |
| `f:event()` | Event signaled at completion | The signal may already have passed |
| `f:cancel()` | `true` on the first HTTP cancellation request, otherwise `false` | `false` |

Prefer `await` for a single future. When waiting on a future alongside other
events, check `f:poll()` before each wait. Reading a future again returns the
same successful objects, including the same cursor for an open file.
Only [HTTP requests](http.md#cancellation) support cancellation. Dropping a
pending future leaves its operation running.

## Diagnose an unexpected exit

A failed operation such as reading a missing file returns a [structured error](fs-assets.md#errors).
Invalid arguments can raise immediately. An uncaught task error stops the
other queued and waiting tasks and makes the desktop process exit with a
failure status. Look for the Lua traceback in the log.

A task that holds a [window frame](presentation.md) must present it before it
yields or returns. Load assets before acquiring the frame. During shutdown,
finalizers cannot start new tasks.

For a build configured with `-DLUNA_ENABLE_TRACY=ON`, wrap synchronous work in
`luna.tracy.begin_zone("layout")` and `luna.tracy.end_zone()`. Guard both
calls with `if luna.tracy then ... end` in scripts shared with ordinary builds.
