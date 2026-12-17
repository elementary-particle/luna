local luna = require('luna')

local function thread_references()
  local count = 0
  for _, value in pairs(debug.getregistry()) do
    if type(value) == 'thread' then count = count + 1 end
  end
  return count
end

local initial = thread_references()
local probe = newproxy(true)
getmetatable(probe).__gc = function()
  local retained = thread_references() - initial
  if retained ~= 0 then
    print('retained coroutine references: ' .. retained)
  elseif pcall(luna.start, function() end) then
    print('accepted a task during shutdown')
  else
    print('scheduler cleanup complete')
  end
end
return probe
