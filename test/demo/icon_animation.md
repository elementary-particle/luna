# Run and reuse the icon animation

From the repository root, start the [desktop runtime](../../docs/building.md)
with the demo directory as its game root.

```sh
./build/luna --root test/demo --script icon_animation.lua
```

A small disk separates from a larger disk, leaving a crescent. An orbit
closes around the crescent. After 3.3 seconds the final image stays visible.
The scene uses only paths, rounded rectangles and layers.

| Control | Result |
| --- | --- |
| Left click, tap or **R** | Replay from the beginning |
| **Space** | Pause or resume. After the ending, start again. |
| **Escape** or window close | Exit |

## Follow one frame

[`icon_scene.lua`](icon_scene.lua) builds reusable paints and paths. Its
`draw` function takes elapsed seconds, so you can render any point in the
sequence without replaying earlier frames. It isolates the cutout in a layer
and uses `dst_out` to erase part of the disk.

[`icon_animation.lua`](icon_animation.lua) owns the clock and input. It draws
the scene into a 1024 × 1024 canvas, then `present_canvas` fits that square
inside the current frame and centers it over black. Resize to a wide or tall
window to check that the circles stay round. Pausing stops display waits.
Exposure and resize still trigger a redraw.

## Render a still

Copy `icon_scene.lua` into your game next to `main.lua`. Run this inside a
[Luna task](../../docs/lua-api.md) with `luna` in scope.

```lua
local icon = require("icon_scene")
local canvas = luna.make_canvas(icon.size, icon.size)
local scene = icon.new(canvas)
canvas:clear(0x00000000)
scene.draw(canvas, scene.duration)
local png = assert(canvas:snapshot():encode("png"))
assert(luna.await(luna.fs.cache:write("org.example.hello/icon.png", png)))
```

Use `scene.duration / 2` for the midpoint. Clear the canvas before each
draw to replace the previous image. For playback, reuse `scene` and the
canvas and follow the [frame loop](../../docs/presentation.md).
