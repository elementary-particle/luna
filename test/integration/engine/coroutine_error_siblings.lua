local luna = require('luna')
require('task_cleanup')
local shared, wake = luna.make_event(), luna.make_event()
local waiting = 0

local function wait_for_signal(event)
  waiting = waiting + 1
  luna.wait(event, shared, luna.make_event())
  os.exit(2)
end

luna.start(function() wait_for_signal(shared) end)
luna.start(function() wait_for_signal(wake) end)
luna.start(function()
  assert(waiting == 2)
  collectgarbage()
  wake:signal()
  error('expected coroutine_error_siblings')
end)
luna.start(function() os.exit(3) end)
