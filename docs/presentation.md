# Frames and layout

Use `luna.acquire_frame()` when you have something to show. For a static
screen, draw once and wait for input. For animation, also listen to
`luna.display_event`. The display signal wakes your task. Your script decides
what to draw and when to call `luna.present`.

## Draw one complete frame

1. Finish loading assets and update the scene **before** acquiring a frame.
2. Call `luna.acquire_frame()` inside a [Luna task](lua-api.md). A temporary
   lack of a drawable image returns `nil`, for example during resize or
   suspension. Wait for input or display and retry. A renderer failure raises
   a Lua error.
3. On success, use `frame:size()` for this image. Draw every pixel, including
   the background and any bars. The initial contents are unspecified.
4. Call `luna.present(frame)` exactly once **before yielding or returning**.
   Only one frame may be active. After presentation even `frame:size()` on
   that handle is invalid.

An acquired frame is a temporary drawing destination. To keep the outgoing
scene for a transition, draw it on an [offscreen canvas](canvas.md#images-and-offscreen-canvases)
and save a snapshot. Frames cannot be snapshotted or used as sources.
`present` accepts only the currently acquired frame.

## Fit a scene and map input

This `main.lua` uses a 640 × 360 layout. A square moves across the screen.
Press Space to pause or resume. Tap or left-click the scene to place the
square and pause it. Clicks in the surrounding bars do nothing.

```lua
local luna = require("luna")
local W, H = 640, 360

local function fit(w, h)
  local s = math.min(w / W, h / H)
  return s, (w - W * s) / 2, (h - H * s) / 2
end

local function scene_point(e)
  if not e.x then return end
  local s, left, top = fit(luna.window_size())
  if s <= 0 then return end
  local x, y = (e.x - left) / s, (e.y - top) / s
  if x >= 0 and x < W and y >= 0 and y < H then return x, y end
end

luna.start(function()
  local x, y = 32, H / 2
  local playing, dirty, last = true, true, luna.now()
  while true do
    local now = luna.now()
    if playing then
      x = (x + 120 * (now - last)) % W
      dirty = true
    end
    last = now

    for _, e in ipairs(luna.input.poll_events()) do
      if e.type == "quit" then return end
      if e.type == "window_changed" or e.type == "window_redraw" then
        dirty = true
      elseif e.type == "key_down" and e.scancode == "space" and not e["repeat"] then
        playing = not playing
      elseif e.type == "finger_down"
          or (e.type == "mouse_button_down" and e.button == "left") then
        local px, py = scene_point(e)
        if px then x, y, playing, dirty = px, py, false, true end
      end
    end

    if dirty then
      local frame = luna.acquire_frame()
      if frame then
        local s, left, top = fit(frame:size())
        frame:clear(0xFF101018)
        frame:translate(left, top)
        frame:scale(s, s)
        frame:clip_rect(0, 0, W, H)
        frame:draw_rect(0, 0, W, H, {shader = 0xFF254568})
        frame:draw_rect(x - 16, y - 16, 32, 32, {shader = 0xFFFFCB65})
        luna.present(frame)
        dirty = false
      end
    end

    if playing or dirty then
      luna.wait(luna.input_event, luna.display_event)
    else
      luna.wait(luna.input_event)
    end
  end
end)
```

`luna.window_size()` reports physical window pixels. During resize, the
acquired image can differ, so the example recomputes the transform using
`frame:size()`. Each canvas starts with an identity transform. The game
chooses the layout, scale and clip.

For [input](input.md), subtract the translation and divide by the same
scale. Divide motion deltas by scale alone. If you draw an offscreen canvas
into the window, convert to its backing pixels before calling its hit tests.

## Decide when to wake

| Situation | Wait for |
| --- | --- |
| Finished drawing a static scene | `input_event`. Repaint on `window_changed` and `window_redraw`. |
| Animation running or frame unavailable | `input_event` and `display_event`. Keep the scene dirty until presentation succeeds. |
| Work has its own deadline | Add the second result of `luna.after(seconds)` to the events. |
| Preparing an offscreen image | Await the needed assets. Drawing offscreen requires no window frame or display signal. |

Drain input before waiting. A queued event can wake the task immediately.
Luna arms the display clock only while a task is subscribed and presentation
is active. Signals pause when minimized. Late turns coalesce missed intervals
into a single signal.

## Read display timing

```lua
local target, interval, sequence, skipped, observed = luna.display_timing()
```

| Value | Meaning |
| --- | --- |
| `target` | Estimated next presentation time, one interval beyond the latest due opportunity |
| `interval` | Nominal refresh period from SDL with a 1/60 second fallback |
| `sequence` | Number of signals delivered by the clock |
| `skipped` | Intervals skipped at the last signal |
| `observed` | Time Luna observed that signal |

Times use the `luna.now()` clock in seconds. Before the first signal,
timestamps and sequence are zero. Use elapsed time for simulation and input.
You can sample a visual animation at `target`, but the clock has no compositor
scanout feedback. See [frame pacing diagnostics](testing.md#frame-pacing) for
measuring application submissions.
