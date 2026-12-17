local l = require('luna')
l.start(function()
  local p = l.assets:font(l.fs.game:ref('ABeeZee-Regular.ttf'))
  while not p:poll() do l.wait(p:event()) end
  assert(p:result())
  assert(p:result())
end)
