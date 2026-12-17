-- Package this entry with two different manifest IDs and launch A, B, A.
local luna = require("luna")

luna.start(function()
  local manifest = assert(luna.await(luna.fs.game:read("game.json")))
  local id = assert(luna.json.decode(manifest)).id
  for _, name in ipairs({"user", "cache"}) do
    local root = luna.fs[name]
    local bytes, err = luna.await(root:read("identity.json"))
    local state = {id = id, root = name, visits = 0}
    if bytes then
      state = assert(luna.json.decode(bytes))
      assert(state.id == id and state.root == name, "storage collision in " .. name)
    else
      assert(err.code == "not_found", err.message)
    end
    state.visits = state.visits + 1
    local record = assert(luna.json.encode(state))
    assert(luna.await(root:write("identity.json", record)))
  end
end)
