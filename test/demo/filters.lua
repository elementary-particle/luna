local l = require('luna')
local function present_canvas(source)
  local frame=l.acquire_frame()
  if not frame then return false end
  local w,h=frame:size()
  local sw,sh=source:size()
  local scale=math.min(w/sw,h/sh)
  frame:clear(0xff000000)
  frame:draw_canvas(source,(w-sw*scale)/2,(h-sh*scale)/2,sw*scale,sh*scale)
  l.present(frame)
  return true
end
l.start(function()
  local c = l.make_canvas(192, 144)
  c:clear(0)
  c:draw_rect(20, 20, 150, 90, {shader={type='linear_gradient',x0=20,y0=20,x1=170,y1=110,colors={0xffff6030,0xff2070ff}}})
  c:draw_rrect(45, 45, 85, 85, 20, 20, {shader=0x90ffffff})
  local source = c:snapshot()
  local images = {source}
  local filters = {
    c:pixel_filter{type='saturate',amount=0},
    c:pixel_filter{type='hue_rotate',amount=120},
    c:image_filter{type='blur',sigma_x=4},
    c:image_filter{type='convolution',width=3,kernel={0,-1,0,-1,5,-1,0,-1,0}},
    c:image_filter{type='erode',radius_x=4},
    c:image_filter{type='dilate',radius_x=4},
    c:image_filter{type='displacement',map=source,scale=24,x_channel='r',y_channel='g'},
  }
  for _,f in ipairs(filters) do images[#images+1]=l.window:filter_image(source,f) end
  local g=l.make_canvas(810,330)
  do
    g:clear(0xff202428)
    for i,image in ipairs(images) do
      g:save(); g:translate(10+((i-1)%4)*200,10+math.floor((i-1)/4)*155)
      g:draw_rect(0,0,192,144,{shader={type='image',image=image}})
      g:restore()
    end
  end
  present_canvas(g)
  local _,timer=l.after(2)
  l.wait(timer)

  print('LUNA_FILTER_DEMO passed')
end)
