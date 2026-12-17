# Input

Use events to detect a transition such as a press. Query device state to
check what is held now. Both interfaces live in `luna.input`.

## One action per press

A tap produces finger events. A physical mouse produces mouse events. Luna
disables both directions of SDL emulation and discards simulated events.
A touch leaves the mouse position and buttons alone. Handle both press
types in the same branch for a control that accepts either.

```lua
local luna = require("luna")

luna.start(function()
  while true do
    for _, e in ipairs(luna.input.poll_events()) do
      if e.type == "quit" then return end
      if e.type == "finger_down"
          or (e.type == "mouse_button_down" and e.button == "left") then
        print("Pressed", e.x, e.y)
      elseif e.type == "key_down" and not e["repeat"] then
        print("Key", e.scancode)
      end
    end
    luna.wait(luna.input_event)
  end
end)
```

A real mouse and finger can act at the same time and position. Matching
timestamps or coordinates would discard legitimate presses. Track a touch
drag by the pair `touch_id` and `finger_id`. Release it on `finger_up` **or**
`finger_canceled`. Clear a canceled drag without activating its drop target.

## Read the queue

`poll_events()` returns an array in delivery order and empties the shared
queue. Pick one task to drain it and route actions to other tasks. Otherwise
the first reader consumes events the others expected. Waiting on
`luna.input_event` with unread events returns immediately.

Every event has `type` and `timestamp_ns`. Device IDs and `window_id` appear
when available. A device ID can be zero. Empty string fields may be absent.

| Event type | What to do |
| --- | --- |
| `quit` | Finish pending saves and let all tasks return. |
| `window_changed` | Recheck `luna.window_size()` after a size or density change. Rebuild size-dependent caches. |
| `window_redraw` | Repaint after exposure, restoration or return to the foreground. |
| `mouse_enter`, `mouse_leave` | Update hover state. |
| `mouse_added`, `mouse_removed`, `keyboard_added`, `keyboard_removed` | Update device state using `mouse_id` or `keyboard_id`. |
| `keymap_changed` | Refresh layout-dependent key labels. |

## Mouse and touch coordinates

Use `x` and `y` directly for a pixel-sized frame. They have the same origin
and scale as the canvas. Motion deltas `dx` and `dy` are also physical pixels.
`raw_x` and `raw_y` are SDL window coordinates. `in_bounds` checks the window,
including any bars your layout draws. For a scaled scene, [invert the drawing
transform](presentation.md#fit-a-scene-and-map-input). A finger event can
lack pixel coordinates while the drawable has no size.

| Event type | Additional fields |
| --- | --- |
| `mouse_button_down`, `mouse_button_up` | `mouse_id`, `button`, `down`, `clicks` |
| `mouse_motion` | `mouse_id`, `dx`, `dy`, `state` (button mask) |
| `mouse_wheel` | `mouse_id`, `wheel_x`, `wheel_y`, `integer_x`, `integer_y`, `wheel_direction` |
| `finger_down`, `finger_motion`, `finger_up`, `finger_canceled` | `touch_id`, `finger_id`, `normalized_x`, `normalized_y`, `dx`, `dy`, `pressure` |

Call these functions with a dot, for example `luna.input.mouse_position()`.

| State or control | Result |
| --- | --- |
| `mouse_position()` | Table with `x`, `y`, `raw_x`, `raw_y` and `buttons_mask` |
| `mouse_buttons()` | Table with `mask` and booleans `left`, `middle`, `right`, `x1`, `x2` |
| `is_mouse_button_down("left")` | Current button state |
| `set_relative_mouse_mode(on)`, `capture_mouse(on)`, `show_cursor(on)` | Whether SDL accepted the request |
| `relative_mouse_mode()` | Whether relative mode is active |
| `touch_devices()` | Array of devices with `id`, `type` and optional `name` |
| `touch_fingers(touch_id)` | Array with `id`, `normalized_x`, `normalized_y` and `pressure` per active finger |

## Keyboard and text

Use `scancode` for the physical control and `key` for the layout-dependent
key name. `key_down` and `key_up` also supply `keyboard_id`, `raw`, `down`,
`modifiers_mask`, optional `modifiers` and `repeat`. Access `e["repeat"]`
with brackets because `repeat` is a Lua keyword. For continuous movement,
query `luna.input.is_key_down("w")`. `modifiers()` returns a table with
`mask`, `shift`, `ctrl`, `alt`, `gui`, left/right variants and lock flags.

Call `start_text_input()` when a field gains focus and `stop_text_input()`
when it loses focus. Check `text_input_active()` if you need its state.

- Insert committed `text_input.text` into the document.
- Display `text_editing` separately while the user composes text. It carries
  `text`, `start` and `length`. An empty composition can omit `text`.
- `text_editing_candidates` can supply `candidates`, `selected_candidate`
  and `horizontal` for an input method.

## Gamepads

`luna.input.gamepads()` returns an array with `id`, optional `name`, `type`,
`player_index` and `touchpads`. Use the device ID, independent of the array
index. Refresh the list on `gamepad_added`, `gamepad_removed` or
`gamepad_remapped`. Gamepad events carry `gamepad_id`.

| Event type | Data | Corresponding query |
| --- | --- | --- |
| `gamepad_axis` | `axis`, `value`, `normalized_value` | `gamepad_axis(id, axis)` returns both values in a table or `nil` |
| `gamepad_button_down`, `gamepad_button_up` | `button`, `down` | `gamepad_button_down(id, button)` or `gamepad_buttons(id)` |
| `gamepad_touchpad_down`, `gamepad_touchpad_motion`, `gamepad_touchpad_up` | `touchpad`, `finger`, normalized position and `pressure` | `gamepad_touchpads(id)` returns pads with `finger_count` and `fingers` |
| `gamepad_sensor` | `sensor`, `values` | `gamepad_sensor_data(id, sensor)` returns three numbers in an array or an empty array |

Pass event names such as the reported `axis` or `button` back to the query.
Use `set_gamepad_sensor_enabled(id, "gyro", true)` or the `"accel"` sensor
before sampling. Check the boolean result for device support.

`rumble_gamepad(id, low, high, ms)` and `rumble_gamepad_triggers(id, left, right, ms)`
take strengths from 0 to 65535 and a duration in milliseconds.
`set_gamepad_led(id, r, g, b)` takes channels from 0 to 255. These calls
return false if the device is unavailable or the request fails.
