local l = require('luna')
local weak = setmetatable({}, {__mode='v'})
l.start(function()
  local canvas = l.make_canvas(256, 256)
  local held
  for i=1,160 do
    canvas:clear(0xff123456)
    local image = canvas:snapshot()
    weak[i] = image
    if i==1 then held=image end
    canvas:draw_rect(0,0,256,256,{shader={type='image',image=image}})
    local _, turn = l.after(0); l.wait(turn)
  end
  -- The bounded GC schedule pays debt down at idle wait points. Give the
  -- engine realistic idle opportunities instead of expecting a full step after
  -- every tight-loop iteration.
  local retained=0
  for _=1,1000 do
    retained=0
    for _ in pairs(weak) do retained=retained+1 end
    if retained<40 then break end
    local _, turn = l.after(0.004); l.wait(turn)
  end
  assert(retained<40, 'native snapshots are not collected: '..retained)
  assert(weak[1]==held, 'live image was collected')
end)
