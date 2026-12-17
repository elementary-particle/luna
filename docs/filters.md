# Filter colors and images

Use a **pixel filter** to change each source color independently, for example
to desaturate an inactive button. Use an **image filter** when the result
depends on neighboring pixels, for example to soften a shadow.

Run [the filter gallery](../test/demo/filters.lua) to compare the original
image with seven effects.

```sh
./build/luna --root test/demo --script filters.lua
```

## Make a soft shadow

This example runs inside a [Luna task](lua-api.md). It draws a shape on a
transparent canvas, blurs a snapshot and draws the original over the shadow.

```lua
local mask = luna.make_canvas(240, 120)
mask:clear(0)
mask:draw_rrect(24, 24, 192, 72, 16, 16, {shader = 0xA0000000})
local blur = mask:image_filter({type = "blur", sigma_x = 6})
local shadow = mask:filter_image(mask:snapshot(), blur)

local card = luna.make_canvas(240, 120)
card:clear(0xFFF5F6FA)
card:draw_rect(0, 0, 240, 120, {shader = {type = "image", image = shadow}})
card:draw_rrect(24, 18, 192, 72, 16, 16, {shader = 0xFF247778})
```

`canvas:filter_image(image, filter)` accepts either compiled filter type and
returns a new image with the **same dimensions**. The original is unchanged.
Allow space around a shape before taking the snapshot. Pixels that spread past
the image edges are lost. All distances use source pixels, independent of the
calling canvas's transform or clip.

## Pixel filters

Use `pixel_filter` on a [paint](canvas.md#paints-and-shaders) or on the
paint passed to `save_layer`. Restoring the layer applies the adjustment to
the group. An inline description works in place of a compiled filter.

```lua
local gray = card:pixel_filter({type = "saturate", amount = 0})
card:draw_rect(48, 40, 144, 28, {shader = 0xFFFFCB65, pixel_filter = gray})
```

| `type` | Meaning of `amount` (default 1) |
| --- | --- |
| `brightness` | RGB multiplier |
| `contrast` | RGB scale about 0.5 |
| `opacity` | Alpha multiplier |
| `invert` | 0 leaves RGB unchanged, 1 gives full inversion |
| `saturate` | 0 produces grayscale, 1 preserves the color |
| `hue_rotate` | Hue angle in degrees |
| `luminance_to_alpha` | Writes luminance to alpha and sets RGB to zero. Omit `amount`. |

### Color matrix

Each adjustment compiles to four rows of five coefficients. To sharpen the
transition around half opacity while preserving color, use this matrix.

```lua
local threshold = card:pixel_filter({
  type = "matrix",
  values = {
    1, 0, 0, 0,  0,
    0, 1, 0, 0,  0,
    0, 0, 1, 0,  0,
    0, 0, 0, 8, -3.5
  }
})
```

Each row computes `clamp(aR + bG + cB + dA + bias, 0, 1)` using straight
RGBA in the surface's encoded color space. Zero-alpha input has zero RGB.
Amounts and coefficients must be finite and within ±1,000,000.

Paint alpha takes effect first. The matrix runs next, then Luna premultiplies
the result for coverage and blending. Adding a positive alpha bias can make
an initially transparent source visible within the drawn shape.

## Image filters

Pass one of these tables to `canvas:image_filter` and apply the result with
`filter_image`. Chain operations by passing one output image to the next call.

| `type` | Required fields | Defaults |
| --- | --- | --- |
| `blur` | None | `sigma_x = 0`, `sigma_y = sigma_x`, `edge = "transparent"` |
| `erode`, `dilate` | None | `radius_x = 0`, `radius_y = radius_x` |
| `displacement` | `map` image | `scale = 0`, `x_channel = "a"`, `y_channel = "a"` |
| `convolution` | `kernel` array | `width = 3`, `height = width`, centered target, `bias = 0`, `edge = "clamp"`, `preserve_alpha = false` |

### Blur and morphology

Blur accepts standard deviations from 0 to 256 and edge modes
`"transparent"` and `"clamp"`. Erosion takes a rectangular minimum and
dilation a maximum, independently for each premultiplied channel. Both use
integer radii from 0 to 256 and transparent pixels outside the source.
Zero leaves that axis alone.

### Displacement

The filter samples `map` at the source pixel without resizing. Choose
`"r"`, `"g"`, `"b"` or `"a"` for each channel. For straight channel values
`u` and `v` the source lookup is
`(x + scale * (u - 0.5), y + scale * (v - 0.5))`. A positive horizontal
offset samples to the right, so the content appears to move left.
Out-of-bounds pixels in either image are transparent. Sampling uses the
nearest pixel. Exact half-pixel ties can differ between backends.

### Convolution

```lua
local sharpen = card:image_filter({
  type = "convolution", width = 3,
  kernel = {0, -1, 0, -1, 5, -1, 0, -1, 0},
  preserve_alpha = true
})
local crisp = card:filter_image(card:snapshot(), sharpen)
```

- Supply `width * height` row-major coefficients. Each dimension is an
  integer from 1 to 31 with at most 256 coefficients total.
- `target_x` and `target_y` are zero-based indices. Each defaults to half
  the corresponding dimension rounded down. Choose `"transparent"`,
  `"clamp"` or `"wrap"` for `edge`.
- At each offset `(j - target_x, i - target_y)` the multiplier comes from
  row `height - 1 - i` and column `width - 1 - j`. Both axes reverse.
  A 3 × 1 kernel `{1, 0, 0}` with the default target samples the right neighbor.
- Compute `sum / divisor + bias` per channel in normalized units. The
  divisor defaults to the coefficient sum, or 1 for a zero sum. An explicit
  divisor must be nonzero with a finite reciprocal. The sum of absolute
  coefficients after division cannot exceed 1,000,000.
- By default the filter convolves premultiplied RGBA and clamps RGB to the
  output alpha. `preserve_alpha = true` convolves straight RGB and restores
  the original pixel's alpha.

## Cost and portability

Reuse compiled filters and cache the output until its source or settings
change. Skia uses native filters and can keep images on the GPU. Blend2D
uses CPU buffers, sliding extrema for morphology and a three-box approximation
for larger blurs. A custom convolution costs work proportional to the image
area times the kernel area. Prefer built-in blur for Gaussian effects.

Expect small differences in blur and low-alpha colors. Blend2D uses 8-bit
intermediate pixels for shader filtering. For measurements on your machine,
see the [manual tools](testing.md#pixel-comparisons-and-benchmarks).
