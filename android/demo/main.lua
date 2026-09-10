local luna = require("luna")
luna.set_window_size(720, 1280)
local x, y = 360, 640
local color = 0xFFFFCC66
luna.start(function()
  while true do
    for _, event in ipairs(luna.input.poll_events()) do
      if event.type == "quit" then return end
      if event.type == "finger_down" or event.type == "finger_motion"
          or event.type == "mouse_button_down" or event.type == "mouse_motion" then
        x, y = event.x or x, event.y or y
      end
      if event.type == "finger_down" then
        color = color == 0xFFFFCC66 and 0xFF79D9C2 or 0xFFFFCC66
      end
    end
    luna.window:clear(0xFF1D2026)
    luna.window:draw_rect(40, 40, 640, 12, {shader = 0xFF79D9C2})
    luna.window:draw_rect(x - 70, y - 70, 140, 140, {shader = color})
    luna.next_frame()
  end
end)
