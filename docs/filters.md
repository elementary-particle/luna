# Pixel and image filters

Filters extend the existing shader → paint → geometry coverage → blend model.
Pixel filters transform the source color before coverage and blending. Image
filters sample a completed image. Neither changes canvas transforms or clips.

```lua
local gray = canvas:pixel_filter { type = 'saturate', amount = 0 }
canvas:draw_rect(0, 0, width, height, {
  shader = { type = 'image', image = image },
  pixel_filter = gray,
})

local blur = canvas:image_filter { type = 'blur', sigma_x = 4 }
local softened = canvas:filter_image(image, blur)
```

Factories return immutable userdata that owns its inputs. Reuse compiled filters
and paints; cache filtered images when their source and parameters are unchanged.
Paint tables also accept an inline `pixel_filter` description. `save_layer` accepts
pixel filters and applies them when restoring the layer.

`canvas:filter_image(image, pixel_filter_or_image_filter)` returns a new image.
The source remains unchanged. Output dimensions equal the source dimensions;
outside output is discarded. Add transparent padding to a canvas before taking
its snapshot when a blur or dilation needs room to extend. Distances are source
pixels, unaffected by the calling canvas's transform or clip. A filter can be
applied to a snapshot of any drawn content, including text and grouped layers.
Image filters are explicit image operations, not paint fields in this first API.

## Pixel filters

All channel values and matrix biases are normalized to 0..1. A `matrix` contains
20 row-major values (four rows of five):

```lua
local threshold = canvas:pixel_filter {
  type = 'matrix',
  values = {
    1, 0, 0, 0, 0,
    0, 1, 0, 0, 0,
    0, 0, 1, 0, 0,
    0, 0, 0, 8, -3.5,
  },
}
```

Each output channel is `clamp(dot(row[1..4], RGBA) + row[5], 0, 1)`.
The operation uses **straight (unpremultiplied) RGBA**, then premultiplies the
result for blending. Zero-alpha input has zero RGB. This example remaps alpha
while retaining the straight source color; on a white alpha mask it produces
white with thresholded coverage.

Paint `alpha` multiplies source opacity **before** the pixel filter. Geometry
coverage and destination blending follow the filter. A filter that adds alpha
can therefore make a transparent source visible inside the drawn geometry.

Convenience descriptions compile to the same matrix primitive:

| `type` | `amount` meaning |
| --- | --- |
| `brightness` | RGB multiplier; 1 is identity |
| `contrast` | RGB scale about 0.5; 1 is identity |
| `opacity` | Alpha multiplier; 1 is identity |
| `invert` | 0 is identity, 1 fully inverts RGB |
| `saturate` | SVG saturation matrix; 0 grayscale, 1 identity |
| `hue_rotate` | SVG hue rotation, in degrees |
| `luminance_to_alpha` | SVG luminance to alpha; RGB becomes zero; no amount needed |

Missing `amount` defaults to 1. Coefficients and amounts must be finite and
within ±1,000,000. Results always clamp, including when amounts exceed usual
adjustment ranges.

## Image filters

| `type` | Fields and defaults |
| --- | --- |
| `blur` | `sigma_x=0`, `sigma_y=sigma_x`, `edge='transparent'` |
| `convolution` | `width=3`, `height=width`, required `kernel`, optional `divisor`, `bias=0`, `target_x=floor(width/2)`, `target_y=floor(height/2)`, `edge='clamp'`, `preserve_alpha=false` |
| `erode` / `dilate` | `radius_x=0`, `radius_y=radius_x` |
| `displacement` | Required `map` image, `scale=0`, `x_channel='a'`, `y_channel='a'` |

**Gaussian blur:** sigmas are standard deviations, between 0 and 256. Zero is an
identity on that axis. `edge` can be `transparent` or `clamp`. Blend2D uses a
separable Gaussian for small sigmas and a three-box approximation for larger
sigmas, with running sums whose cost does not grow with radius. Skia uses its
native blur. Small numerical differences between the approximations are expected.

**Convolution:** `kernel` is a row-major array of `width*height` finite numbers.
Dimensions are integers from 1 to 31. Targets are zero-based indices within the
kernel. The kernel is reversed in both axes, as in mathematical convolution:

```
sum(x,y) = Σ source(x + j - target_x, y + i - target_y)
             * kernel(height - 1 - i, width - 1 - j)
```

`divisor` defaults to the kernel sum, or 1 when the sum is zero. An explicit
zero divisor is invalid. The result is `sum/divisor + bias`. With
`preserve_alpha=false`, all four premultiplied channels participate and RGB is
clamped to the resulting alpha. With `true`, RGB is unpremultiplied before
convolution and the original pixel's alpha is restored afterwards. Bias is in
normalized units. This follows Skia's generic convolution bias convention;
it does not implement SVG's alpha-weighted RGB bias for convolved alpha.

`edge` accepts `transparent`, `clamp`, or `wrap`. An asymmetric kernel makes
orientation observable; for example `{1,0,0}` with width 3, height 1 and target_x
1 samples the pixel to the right. A generic kernel costs O(pixels × kernel area);
use `blur` instead of a large Gaussian convolution kernel.

**Morphology:** rectangular, per-channel minimum (`erode`) or maximum (`dilate`)
of premultiplied RGBA, with integer radii from 0 to 256 and transparent pixels
outside the source. A zero radius is identity on that axis. The CPU implementation
uses separable sliding extrema, with cost independent of radius.

**Displacement:** the map is sampled at source-pixel coordinates, without scaling.
A smaller map is transparent outside its dimensions. Channels are `r`, `g`, `b`,
or `a`, read as straight RGBA. The sampled source position is
`(x + scale*(map[x_channel]-0.5), y + scale*(map[y_channel]-0.5))`.
Source sampling is nearest-neighbor, transparent outside the source. Positive
scale offsets the sampled position, so apparent content motion is opposite.

## Backends and scope

Skia evaluates filters through its native color/image filters on compatible
surfaces, retaining GPU images on the GPU. Blend2D evaluates image filters on
CPU buffers and composites the result. Constant-color pixel filters avoid an
intermediate image; general shader pixel filters rasterize only the affected
bounds before filtering and applying geometry coverage.

The API operates in the existing surface's encoded color space (currently sRGB
channel values), not SVG's default linearRGB filter space. It borrows the matrix,
saturation, hue, morphology and displacement operations from
[SVG Filter Effects](https://www.w3.org/TR/filter-effects-1/); it is not an SVG
filter-document interpreter. There is no implicit filter graph, automatic output
bounds expansion, custom shader language, or linearRGB mode in this initial API.

Convolution is limited to 256 coefficients in total to match Skia's native
implementation. The sum of absolute normalized coefficients must not exceed
1,000,000. These limits are validated when compiling the filter on both backends.
Exact half-pixel displacement ties may select either adjacent texel. Blend2D
shader filtering uses 8-bit intermediate pixels; unpremultiplying very low alpha
can therefore amplify quantization differences from Skia's shader evaluation.

For local CPU timings, build and run `luna_filters_bench`. It measures 1920×1080
kernels, including output allocation but excluding uploads and composition. This
machine measured roughly 5 ms for alpha thresholding, 4 ms for RGB inversion,
80 ms for sigma-8 blur, 52 ms for radius-8 dilation, 109 ms for a 3×3 convolution,
and 17 ms for displacement. These are initial single-thread CPU measurements,
not frame-time guarantees; full-screen spatial filters need caching or further
optimization on the CPU backend.

Run the visual demo with:

```sh
LUNA_BACKEND=skia build/luna --root test/demo --script filters.lua
LUNA_BACKEND=blend2d build/luna --root test/demo --script filters.lua
```
