local l=require('luna')
l.start(function()
  collectgarbage('collect');collectgarbage('stop')
  local weak=setmetatable({}, {__mode='v'})
  local value={};weak[1]=value;value=nil
  for i=1,20 do local _,turn=l.after(0);l.wait(turn) end
  assert(weak[1]~=nil,'engine forced collection without native allocation')
  collectgarbage('restart');collectgarbage('collect')
  assert(weak[1]==nil)
end)
