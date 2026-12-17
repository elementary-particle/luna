# Drawing on a canvas

| Use | When you need |
| --- | --- |
| `luna.acquire_frame()` | A temporary window canvas. Follow the [frame rules](presentation.md#draw-one-complete-frame). |
| `luna.make_canvas(width, height)` | A persistent offscreen canvas with positive pixel dimensions |
| `luna.window` | A factory for paints, fonts, paths, shaders, paragraphs and filters without acquiring a frame |

Use `:` for methods. The examples assume a [running task](lua-api.md) with
`luna` in scope. Run the snippets in order to draw a tile, make a thumbnail
and add a label.

## Draw a tile

```lua
local canvas = luna.make_canvas(320, 180)
canvas:clear(0xFF192338)
local sky = canvas:paint({
  shader = {
    type = "linear_gradient", x0 = 0, y0 = 0, x1 = 0, y1 = 148,
    colors = {0xFF78D5CF, 0xFF2967AD}
  }
})
local peak = canvas:path("M0 148 L144 28 L288 148 Z")

canvas:save()
canvas:translate(16, 16)
canvas:clip_rrect(0, 0, 288, 148, 16, 16)
canvas:draw_rect(0, 0, 288, 148, sky)
canvas:draw_path(peak, {shader = 0xFFEDF5FF})
assert(canvas:hit_test_path(peak, 160, 116))
canvas:restore()
```

`clear(color)` fills the canvas. Colors are packed `0xAARRGGBB`, so
`0xFFFF0000` is opaque red and `0x00000000` is transparent. The origin is
at the top left. `canvas:size()` returns backing width and height in pixels,
independent of transforms and saved layers.

## Geometry, transforms and clips

`save()` saves the transform and clip. Match it with `restore()`.
`save_layer(paint)` instead draws into an isolated group. Restoring composites
that group using the optional paint. For example, `save_layer({alpha = 0.5})`
fades the entire group once, including overlapping shapes.

Apply `translate(dx, dy)`, `scale(sx, sy)`, `skew(sx, sy)` and
`rotate(radians)` to subsequent geometry. Clip calls restrict later draws
until you restore the previous state.

| Shape | Draw | Clip |
| --- | --- | --- |
| Rectangle | `draw_rect(x, y, w, h, paint)` | `clip_rect(x, y, w, h)` |
| Rounded rectangle | `draw_rrect(x, y, w, h, rx, ry, paint)` | `clip_rrect(x, y, w, h, rx, ry)` |
| Path | `draw_path(path, paint)` | `clip_path(path)` |

`hit_test_rect(x, y, w, h, px, py)` and `hit_test_path(path, px, py)`
test transformed geometry. Supply the point in **canvas backing pixels**.
The tile example tests the local point (144, 100) after translating it to
(160, 116). For an offscreen canvas, first [map window input](presentation.md#fit-a-scene-and-map-input)
into that canvas. See the [interactive hit tests](../test/demo/hit_testing_ui_demo.lua).

### Paths

`canvas:path()` starts empty. Build a contour with the following methods.

| Method | Adds |
| --- | --- |
| `move_to(x, y)`, `line_to(x, y)` | A new contour or a straight segment |
| `quad_to(cx, cy, x, y)` | Quadratic curve with one control point |
| `cubic_to(cx1, cy1, cx2, cy2, x, y)` | Cubic curve with two control points |
| `arc_to(rx, ry, degrees, large_arc, sweep, x, y)` | Elliptical arc with two boolean flags and rotation in **degrees** |
| `close()` | Closing segment to the contour start |

Use `path:reset()` to reuse a path. `path:set_fill_type("even_odd")` makes
nested contours alternate between filled and empty. `"winding"` uses contour
direction. Both backends parse SVG path data, including relative commands,
either as a string or as `{svg = "...", fill_type = "even_odd"}`.
Pass the path's `d` data alone. Only Skia provides `path:to_svg_string(relative)`.

## Paints and shaders

Pass a paint table to a draw call or compile it once with `canvas:paint(opts)`
for reuse. The same applies to `canvas:shader(opts)`.

| Paint field | Values |
| --- | --- |
| `shader` | Packed color, shader table or compiled shader |
| `style` | `"fill"` or, for example, `{type = "stroke", width = 3}` |
| `alpha` | Opacity multiplier from 0 to 1 |
| `blend_mode` | Defaults to `"src_over"`. Use `"dst_out"` to cut a hole in a layer. |
| `pixel_filter` | [Pixel adjustment](filters.md#pixel-filters) as a table or compiled filter |

| Shader `type` | Fields |
| --- | --- |
| `solid_color` | `color` |
| `linear_gradient` | `x0`, `y0`, `x1`, `y1`, `colors` and optional `positions` |
| `radial_gradient` | `cx`, `cy`, `radius`, `colors` and optional `positions` |
| `image` | `image` and optional `sampling` |

Gradients take at least two colors and an optional matching array of stop
positions from 0 to 1. Gradients and images accept `tile_mode` of `"clamp"`
(default), `"repeat"`, `"mirror"` or `"decal"`. Sampling choices are
`"nearest"`, `"linear"` (default) and `"cubic"`. Blend2D maps cubic to
linear and decal to padded edges. Clip explicitly for portable hard edges.

For the full list of blend modes, see the [shared paint options](../src/render/bindings/helper.lua).
The [icon demo](../test/demo/icon_animation.md) uses an isolated layer and
`dst_out` to animate a cutout.

## Images and offscreen canvases

```lua
local preview = luna.make_canvas(160, 90)
preview:clear(0)
preview:draw_canvas(canvas, 0, 0, 160, 90)
local image = preview:snapshot()
local png = assert(image:encode("png"))
assert(luna.await(luna.fs.cache:write("org.example.hello/preview.png", png)))
```

`dest:draw_canvas(source, x, y, w, h)` draws a different offscreen canvas
with linear sampling and source-over blending. The destination transform
and clip apply. Coordinates default to zero. Omit both dimensions for
native size or supply two finite positive dimensions. Later changes to the
source leave the issued draw intact.

`snapshot()` captures a reusable image. A [loaded image](fs-assets.md#load-an-image-font-or-sound)
works the same way as a snapshot. Draw it as a shader, using the transform
to position its origin.

```lua
canvas:save()
canvas:translate(80, 45)
canvas:draw_rect(0, 0, 160, 90, {
  shader = {type = "image", image = image, sampling = "linear"}
})
canvas:restore()
```

`image:encode()` defaults to PNG and returns a binary string preserving
alpha. PNG is the only accepted format. Encoding a destroyed image or a
failed readback returns `nil, message`. Encoding is synchronous and can
wait for GPU work on Skia. Resize before encoding and keep this step outside
animation loops. `image:destroy()` releases an image you have finished using.

## Text

Register the font **before** acquiring a frame. This example uses the
[ABeeZee fixture](../test/assets/ABeeZee-Regular.ttf) at `assets/ABeeZee-Regular.ttf`
under the game root. Select its family by name after registration.

```lua
local file = luna.fs.game:ref("assets/ABeeZee-Regular.ttf")
assert(luna.await(luna.assets:font(file)))
local font = canvas:font({family = "ABeeZee", size = 20})
local ink = canvas:paint({shader = 0xFFFFFFFF})
local metrics = canvas:measure_text("Summit", font, ink)
canvas:draw_text("Summit", (320 - metrics.advance_width) / 2, 36, font, ink)

local caption = canvas:paragraph({
  width = 280, align = "center", max_lines = 2, ellipsis = "...",
  font = font, color = 0xFFFFFFFF,
  segments = {
    {text = "Trail "},
    {text = "open", color = 0xFFFFCB65}
  }
})
canvas:draw_paragraph(caption, 20, 135)
print(caption:measure().line_count)
```

`draw_text` takes a baseline position. `measure_text` returns `advance_width`,
ink bounds (`bounds_x`, `bounds_y`, `bounds_w`, `bounds_h`), `ascent`,
`descent`, `leading` and `line_height`. Choose `weight`, `width` and `slant`
on a named family either directly or inside a `style` table. Use one form.

`draw_paragraph` takes the top-left position. Provide a width and at least
one segment with `text`. Each segment can override the default font and
color. Set `align` to `"left"`, `"center"` or `"right"`.

`paragraph:measure()` returns `width`, `height`, `longest_line`,
`min_intrinsic_width`, `max_intrinsic_width`, `alphabetic_baseline`,
`ideographic_baseline`, `did_exceed_max_lines`, `line_count`, `line_height`
and `lines`. Each line includes `start_index`, `end_index`, `ascent`,
`descent`, `height`, `width`, `left` and `baseline`.

Run the [text demo](../test/demo/text_rendering_demo.lua) from the repository
root. Its font lives under `test/assets`, so use `test` as the game root.

```sh
./build/luna --root test --script demo/text_rendering_demo.lua
```
