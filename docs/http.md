# HTTP and HTTPS

`luna.http.request(options)` starts a request and returns a [future](lua-api.md#collect-a-future).
Use HTTPS for updates and private data. Plain HTTP sends unauthenticated,
unencrypted data. Games run as trusted code and can use either protocol
without a prompt.

## Check for changes

This helper runs inside a Luna task. Keep the ETag with the exact bytes it
validates. Pass `nil` for the first request or after discarding invalid data.

```lua
local luna = require("luna")

local function fetch(url, etag)
  local request = luna.http.request {
    url = url,
    headers = {["If-None-Match"] = etag},
    timeout = 10,
    max_bytes = 2 * 1024 * 1024,
  }
  local response, err = luna.await(request)
  if not response then return nil, err.message end
  if response.status == 304 then return nil, "unchanged" end
  if response.status ~= 200 then return nil, "HTTP " .. response.status end
  return response.body, response.headers.etag
end
```

Use a separate `luna.start` task if input and drawing should continue
during the transfer. Validate the returned data before replacing a working
copy. The blob can go directly to [`luna.json.decode` or `luna.fs.user:write`](fs-assets.md).
The game owns caching, validation, retry policy and any UI refresh.

## Request options

| Field | Value |
| --- | --- |
| `url` | Required absolute `http://` or `https://` URL |
| `method` | HTTP method token, default `"GET"`. Use uppercase standard names. |
| `headers` | Optional table of string names to string values. Line breaks and NULs are invalid. |
| `body` | Optional binary string or immutable blob. Omit for `HEAD`. |
| `timeout` | Positive seconds, default 15. Fractional seconds round up to milliseconds. Connection setup including DNS and TLS also has a 5 second limit. |
| `max_bytes` | Maximum decoded response body in bytes, default 4 MiB. Integer from 0 to 16 MiB. |

For a JSON POST, encode the body and set the content type explicitly.

```lua
local body, err = luna.json.encode({language = "en"})
if not body then return nil, err end
return luna.await(luna.http.request {
  url = endpoint, method = "POST", body = body,
  headers = {["Content-Type"] = "application/json"},
})
```

Luna requests gzip compression and decodes it automatically. A game can
have eight outstanding transfers, including completions awaiting publication.
The response header budget is 64 KiB per request. Luna does not follow
redirects, store cookies, or cache responses automatically.

## Results and errors

A completed HTTP exchange returns a table, including for 3xx, 4xx and 5xx
responses. `status` is the numeric HTTP status. `headers` uses lowercase
names and keeps the last value for a repeated name. `body` is an immutable
blob, possibly empty. It is absent for `HEAD` and 304 responses.

Invalid arguments raise immediately. Operational failures return `nil, err`
with `code`, `message`, `operation` and `native_code`. Use `code` for decisions.

| Code | Meaning |
| --- | --- |
| `cancelled` | A caller cancelled the pending transfer |
| `timeout` | Connection or total deadline expired |
| `budget_exceeded` | Outstanding request, header or response size limit reached |
| `tls_error` | TLS handshake or certificate verification failed |
| `invalid_url`, `dns_error`, `connect_error` | URL parsing, name lookup or connection failed |
| `unsupported`, `network_error` | Missing runtime capability or another transfer failure |

## Cancellation

Keep the returned future where another task can call `request:cancel()`.
It returns `true` once while pending. The request then settles with
`nil, err` and `err.code == "cancelled"` for every waiter. Cancellation
wins until the result is published to Lua. It cannot undo server-side
changes. Repeated cancellation and cancellation after settlement return
`false`.

Dropping the future leaves the transfer running. On quit, cancel requests
that other tasks are awaiting so those tasks can return. Engine shutdown
aborts remaining transfers. An active Lua task keeps the engine alive.

## Certificate trust

Luna always verifies the server certificate chain and hostname for HTTPS.
The desktop builds use Schannel on Windows and OpenSSL with distribution
roots on Linux. On Linux, the host can specify a PEM bundle through
`SSL_CERT_FILE`. Android packages a [Mozilla CA bundle](https://curl.se/docs/caextract.html)
with Luna. Its trust list updates with the app and can differ from the
Android system or an enterprise device's custom trust settings.
