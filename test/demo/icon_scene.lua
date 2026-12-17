-- Native, asset-free construction of output/branding/luna-icon.svg.
-- draw(canvas, seconds) is deterministic and leaves the background untouched.
local M = { duration = 3.3, size = 1024 }

local pi, sin, cos, sqrt = math.pi, math.sin, math.cos, math.sqrt
local color = 0xFF25256B
local cx, cy, radius = 512, 402, 238
local satellite_radius, orbit_radius = 44, 304
local initial_distance = radius - satellite_radius -- internally tangent
local diagonal = 1 / sqrt(2)
-- Center selected by the final SVG's large, clockwise inner arc.
local cutout_x, cutout_y = 576.484043, 337.515957

local function progress(t, start, duration)
  return math.max(0, math.min(1, (t - start) / duration))
end

local function ease(t)
  return t * t * t * (t * (t * 6 - 15) + 10)
end

local function mix(a, b, t)
  return a + (b - a) * t
end

local function circle(canvas, x, y, r, paint)
  canvas:draw_rrect(x - r, y - r, r * 2, r * 2, r, r, paint)
end

-- Two arc commands also cover a full circle, whose endpoints coincide.
local function arc(path, x, y, r, start, sweep)
  path:reset()
  path:move_to(x + r * cos(start), y + r * sin(start))
  local mid, finish = start + sweep / 2, start + sweep
  path:arc_to(r, r, 0, false, sweep > 0,
    x + r * cos(mid), y + r * sin(mid))
  path:arc_to(r, r, 0, false, sweep > 0,
    x + r * cos(finish), y + r * sin(finish))
end

function M.new(factory)
  local fill = factory:paint({ shader = color })
  local erase = factory:paint({ shader = 0xFFFFFFFF, blend_mode = "dst_out" })
  local cut_stroke = factory:paint({ shader = 0xFFFFFFFF,
    blend_mode = "dst_out", style = { type = "stroke", width = 6 } })
  local orbit_stroke = factory:paint({ shader = color,
    style = { type = "stroke", width = 14 } })
  local cut_path, orbit_path = factory:path(), factory:path()

  local function draw(canvas, seconds)
    local cut = ease(progress(seconds, 0.35, 0.75))
    local separate = ease(progress(seconds, 1.1, 1.55))
    local orbit = ease(progress(seconds, 2.05, 1.05))
    local initial_x = cx + initial_distance * diagonal
    local initial_y = cy - initial_distance * diagonal

    canvas:save()
    -- Match the icon SVG's square viewBox (180, 34, 664, 664), including
    -- its symbol translation of (26, 0). No space is reserved for lettering.
    canvas:scale(M.size / 664, M.size / 664)
    canvas:translate(26 - 180, -34)
    -- Erase within an isolated layer: the hole is transparent on any backdrop.
    canvas:save_layer()
    circle(canvas, cx, cy, radius, fill)
    if seconds < 1.1 then
      if cut > 0 then
        arc(cut_path, initial_x, initial_y, satellite_radius + 3,
          -pi / 4, cut * 2 * pi)
        canvas:draw_path(cut_path, cut_stroke)
      end
    else
      -- The same cut grows inward to the final SVG's offset circular cutout.
      circle(canvas, mix(initial_x, cutout_x, separate),
        mix(initial_y, cutout_y, separate), mix(satellite_radius + 6, 211, separate), erase)
    end
    canvas:restore()

    if seconds >= 1.1 then
      local distance = mix(initial_distance, orbit_radius, separate)
      circle(canvas, cx + distance * diagonal, cy - distance * diagonal,
        satellite_radius, fill)
    end

    if orbit > 0 then
      -- Reveal from next to the satellite, around the top and down the left.
      local start = 302 * pi / 180
      local sweep = -167 * pi / 180 * orbit
      arc(orbit_path, cx, cy, orbit_radius, start, sweep)
      canvas:draw_path(orbit_path, orbit_stroke)
      circle(canvas, cx + orbit_radius * cos(start), cy + orbit_radius * sin(start), 7, fill)
      circle(canvas, cx + orbit_radius * cos(start + sweep),
        cy + orbit_radius * sin(start + sweep), 7, fill)
    end
    canvas:restore()

  end

  return { draw = draw, duration = M.duration }
end

return M
