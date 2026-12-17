local l = require('luna')
local e, other = l.make_event(), l.make_event()
local resumed = 0
l.start(function()
  local index = l.wait(e, e, other)
  assert(index == 1 or index == 2)
  resumed = resumed + 1
end)
l.start(function()
  l.wait(e)
  resumed = resumed + 1
end)
l.start(function()
  e:signal()
  other:signal()
  local _, turn = l.after(0); l.wait(turn)
  assert(resumed == 2)
end)
