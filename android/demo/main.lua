local luna = require("luna")
local x,y,color=360,640,0xFFFFCC66
local function viewport()
  local w,h=luna.window_size()
  local scale=math.min(w/720,h/1280)
  return scale,(w-720*scale)/2,(h-1280*scale)/2
end
luna.start(function()
  while true do
    local scale,left,top=viewport()
    for _,event in ipairs(luna.input.poll_events()) do
      if event.type=="quit" then return end
      if event.x and event.y then x,y=(event.x-left)/scale,(event.y-top)/scale end
      if event.type=="finger_down" then color=color==0xFFFFCC66 and 0xFF79D9C2 or 0xFFFFCC66 end
    end
    local frame=luna.acquire_frame()
    if frame then
      local w,h=frame:size()
      local fit=math.min(w/720,h/1280)
      frame:clear(0xff000000)
      frame:translate((w-720*fit)/2,(h-1280*fit)/2)
      frame:scale(fit,fit)
      frame:clip_rect(0,0,720,1280)
      frame:clear(0xFF1D2026)
      frame:draw_rect(40,40,640,12,{shader=0xFF79D9C2})
      frame:draw_rect(x-70,y-70,140,140,{shader=color})
      luna.present(frame)
    end
    luna.wait(luna.input_event,luna.display_event)
  end
end)
