local luna = require("luna")
local request = luna.http.request
local url = "http://127.0.0.1:" .. os.getenv("TEST_HTTP")
local tls = "https://localhost:" .. os.getenv("TEST_HTTPS")
local mode = os.getenv("TEST_MODE")

local function failure(f, code)
  local value, err = luna.await(f)
  assert(value == nil and err.code == code, err and err.message or code)
  assert(err.operation == "http.request" and type(err.native_code) == "number")
  local done, ok = f:poll()
  assert(done and not ok and not f:cancel())
  local _, again = f:result()
  assert(again.code == code)
end

local function get(path)
  return request {url = url .. path}
end

luna.start(function()
  if mode == "untrusted" then
    failure(request {url = tls .. "/data"}, "tls_error")
  elseif mode == "shutdown" then
    -- Unclaimed active transfers cannot hold up the final task's exit.
    for i = 1, 4 do get("/stall") end
    collectgarbage()
    local _, alarm = luna.after(0.1)
    luna.wait(alarm)
  else
    for _, opts in ipairs({
      {}, {url = "file:///tmp/example"}, {url = "example.com"},
      {url = url .. "\0x"}, {url = url, method = "GET\r\n"},
      {url = url, headers = {["X: Bad"] = "v"}},
      {url = url, headers = {X = "v\r\nY: v"}},
      {url = url, timeout = 0}, {url = url, timeout = math.huge},
      {url = url, max_bytes = -1}, {url = url, max_bytes = 1.5},
      {url = url, max_bytes = 16 * 1024 * 1024 + 1},
      {url = url, body = {}}, {url = url, method = "HEAD", body = "x"},
    }) do
      assert(not pcall(request, opts))
    end

    local pending = get("/data")
    local r = assert(luna.await(pending))
    assert(r.status == 200 and r.body:size() == 3 and r.body:string() == "a\0b")
    assert(r.headers.etag == '"first"' and r.headers["x-repeat"] == "b")
    assert(r.headers["x-hint"] == nil and pending:result() == r and not pending:cancel())
    assert(luna.await(luna.fs.user:write("received", r.body)))
    local file = luna.fs.user:read("received")
    assert(not file:cancel() and luna.await(file):string() == "a\0b")
    local conditional = assert(luna.await(request {
      url = url .. "/data", headers = {["If-None-Match"] = r.headers.etag}
    }))
    assert(conditional.status == 304 and conditional.body == nil)
    local head = assert(luna.await(request {url = url .. "/data", method = "HEAD"}))
    assert(head.status == 200 and not head.body)
    for method, body in pairs({POST = "a\0b", PATCH = r.body}) do
      local echo = assert(luna.await(request {method = method, url = url, body = body}))
      assert(echo.status == 201 and echo.body:string() == method .. ":a\0b")
    end
    assert(luna.await(get("/redirect")).status == 302)
    local missing = assert(luna.await(get("/missing")))
    assert(missing.status == 404 and missing.body:string() == "missing")
    assert(luna.await(get("/gzip")).body:size() == 65536)
    for _, path in ipairs({"/gzip", "/unbounded", "/headers"}) do
      failure(request {url = url .. path, max_bytes = 1024}, "budget_exceeded")
    end
    assert(luna.await(request {url = tls .. "/data"}).status == 200)
    failure(request {url = "https://127.0.0.1:" .. os.getenv("TEST_HTTPS")}, "tls_error")
    failure(request {url = url .. "/stall", timeout = 0.1}, "timeout")

    local fast = get("/stall")
    assert(fast:cancel() and not fast:cancel())
    failure(fast, "cancelled")
    local slow = get("/stall")
    local quick = get("/data")
    while not quick:poll() do luna.wait(quick:event()) end
    assert(quick:result().status == 200 and not slow:poll())
    assert(slow:cancel())
    failure(slow, "cancelled")
    local requests = {}
    for i = 1, 8 do requests[i] = get("/stall") end
    failure(get("/data"), "budget_exceeded")
    -- HTTP cannot starve filesystem workers. Both waiters must see cancellation.
    local shared = requests[1]
    local other, finished = false, luna.make_event()
    luna.start(function()
      failure(shared, "cancelled")
      other = true
      finished:signal()
    end)
    assert(luna.await(luna.fs.user:read("received")):size() == 3)
    local _, alarm = luna.after(0.05)
    luna.wait(alarm)
    for _, f in ipairs(requests) do assert(f:cancel() and not f:cancel()) end
    for _, f in ipairs(requests) do failure(f, "cancelled") end
    while not other do luna.wait(finished) end
    assert(luna.await(get("/data")).status == 200)
  end
  print("HTTP_OK")
end)
