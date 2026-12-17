local l=require('luna')
local phase,draws,touches,x='idle',0,0,0
local report={}
local function record(key,value) report[key]=value;assert(l.await(l.fs.user:write('event-report.json',assert(l.json.encode(report))))) end
local function publish()
 local c=l.acquire_frame()
 if not c then return end
 local w,h=c:size()
 c:scale(w/640,h/360)
 draws=draws+1
 c:clear(phase=='animate' and 0xff203858 or 0xff204830)
 c:draw_rect(x,140,80,80,{shader=0xffffcc66})
 l.present(c)
end
l.start(function()
 publish()
 while true do
  l.wait(l.input_event)
  for _,e in ipairs(l.input.poll_events()) do
   if e.type=='finger_down' or e.type=='mouse_button_down' then
    touches=touches+1;x=(x+80)%560;publish();print('EVENT_TEST input',touches,l.now());record('touches',touches)
   elseif e.type=='window_changed' or e.type=='window_redraw' then publish()
   elseif e.type=='quit' then return end
  end
 end
end)
local function sleep(t) local _,e=l.after(t);l.wait(e) end
l.start(function()
 sleep(1)
 record('idle_begin',draws)
 sleep(10)
 record('idle_end',draws)
 -- Pure offscreen work must leave the presented frame alone.
 local before=draws
 local c=l.make_canvas(32,32);c:clear(0xffabcdef);local image=c:snapshot()
 assert(image);sleep(.2);assert(draws==before,'offscreen work redrew window')
 record('offscreen_pass',true)
 phase='animate';local start=l.now()
 for i=1,120 do x=i*4%560;publish();sleep(1/60) end
 record('animation_seconds',l.now()-start);record('draws',draws)
 phase='idle';publish();sleep(0)
 sleep(.05);start=l.now()
 assert(l.await(l.fs.game:read('main.lua')))
 assert(l.now()-start<.5,'asset completion took too long')
 record('asset_seconds',l.now()-start)
 record('complete',true)
end)
