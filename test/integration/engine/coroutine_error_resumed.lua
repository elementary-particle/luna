local luna = require('luna')
require('task_cleanup')
local shared = luna.make_event()
local _, pending = luna.after(60)
local waiting = 0

local function wait_for_signal()
  waiting = waiting + 1
  luna.wait(shared, pending)
  os.exit(2)
end

luna.start(wait_for_signal)
luna.start(function()
  local _, turn = luna.after(0)
  assert(luna.wait(turn) == 1)
  assert(waiting == 2)
  luna.start(function() os.exit(3) end)
  error('expected coroutine_error_resumed')
end)
luna.start(wait_for_signal)
