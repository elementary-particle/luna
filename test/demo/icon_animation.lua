local luna = require("luna")
-- Run: LUNA_BACKEND=blend2d build/luna --root test/demo --script icon_animation.lua
local function present_canvas(source)
  local frame=luna.acquire_frame()
  if not frame then return false end
  local w,h=frame:size()
  local sw,sh=source:size()
  local scale=math.min(w/sw,h/sh)
  frame:clear(0xff000000)
  frame:draw_canvas(source,(w-sw*scale)/2,(h-sh*scale)/2,sw*scale,sh*scale)
  luna.present(frame)
  return true
end
-- Click/tap or R: replay. Space: pause/resume. Escape: close.
local icon = require("icon_scene")


luna.start(function()
  local canvas = luna.make_canvas(icon.size, icon.size)
  local scene = icon.new(canvas)
  local elapsed, last = 0, luna.now()
  local playing, dirty = true, true

  while true do
    local now = luna.now()
    if playing then
      elapsed = math.min(scene.duration, elapsed + now - last)
      dirty = true
      if elapsed >= scene.duration then playing = false end
    end
    last = now

    for _, event in ipairs(luna.input.poll_events()) do
      if event.type == "window_changed" or event.type == "window_redraw" then dirty = true end
      local key_down = event.type == "key_down" and not event["repeat"]
      if event.type == "quit" or (key_down and event.scancode == "escape") then

        return
      elseif event.type == "mouse_button_down" and event.button == "left"
        or event.type == "finger_down" or (key_down and event.scancode == "r") then
        elapsed, playing, dirty = 0, true, true
      elseif key_down and event.scancode == "space" then
        if elapsed >= scene.duration then elapsed, dirty = 0, true end
        playing = not playing
      end
    end

    if dirty then
      canvas:clear(0xFFFFFFFF)
      scene.draw(canvas, elapsed)
      dirty = not present_canvas(canvas)
    end

    if playing or dirty then
      luna.wait(luna.input_event, luna.display_event)
    else
      -- Keep the last presented image visible without continually drawing frames.
      luna.wait(luna.input_event)
    end
  end
end)
