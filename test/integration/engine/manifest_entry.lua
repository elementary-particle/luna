local l = require('luna')
assert(require('modules.test').marker == 'vfs-mounted')
assert(not pcall(require, 'engine-regression.content.modules.test'))
l.start(function()
  local info = assert(l.await(l.fs.game:stat('modules/test.lua')))
  assert(info.kind == 'file')
  local entries = assert(l.await(l.fs.game:list('modules')))
  assert(#entries == 1 and entries[1].path == 'modules/test.lua')
  local read = assert(l.await(l.fs.game:read('modules/test.lua')))
  assert(read:string():find('vfs%-mounted'))
  -- The runner starts this game twice with distinct effective IDs. Neither
  -- launch should see the other's files, even at identical relative paths.
  for _, name in ipairs({'user', 'cache'}) do
    local root = l.fs[name]
    local old, err = l.await(root:read('identity'))
    assert(old == nil and err.code == 'not_found', name .. ' directory was shared')
    assert(l.await(root:write('identity', name)))
  end
end)
