# Files, saves and assets

Choose a root before choosing a path. A game uses the same `luna.fs.game`
calls whether it runs from a directory or a [bundle](game-archive.md).

| Root | Use it for | Access |
| --- | --- | --- |
| `luna.fs.game` | Scripts, fonts, images and other shipped files | Read only |
| `luna.fs.user` | Saves and settings that must survive a restart | Read and write |
| `luna.fs.cache` | Previews and other data you can regenerate | Read and write |

Luna selects both writable roots by [game ID](game-archive.md#gamejson).
Two games with different IDs can each write `progress.json` without a path
prefix. Copies of a game with the same ID share their data. On [Android](../android/README.md#save-files),
the system can evict cache files. Keep irreplaceable data in `luna.fs.user`.

## Load and update a save

This example counts launches. It creates a new save only if the file is
missing. A parse or permission error stops the update so the previous data
stays available for recovery.

```lua
local luna = require("luna")

luna.start(function()
  local user = luna.fs.user
  local path = "progress.json"
  local bytes, read_error = luna.await(user:read(path))
  local state

  if bytes then
    local value, parse_error = luna.json.decode(bytes)
    if parse_error then error(parse_error.message) end
    assert(type(value) == "table" and type(value.launches) == "number",
           "Invalid progress file")
    state = value
  elseif read_error.code == "not_found" then
    state = {launches = 0}
  else
    error(read_error.message)
  end

  state.launches = state.launches + 1
  local encoded, encode_error = luna.json.encode(state)
  if not encoded then error(encode_error.message) end
  local ok, write_error = luna.await(user:write(path, encoded))
  if not ok then error(write_error.message) end
  print("Launches", state.launches)
end)
```

`luna.json.encode(value)` and `luna.json.decode(string_or_blob)` run
synchronously. Dense tables indexed from 1 encode as arrays, including
`{}` which becomes `[]`. Use string keys for objects. JSON `null` decodes to
Lua `nil`, so a null field disappears from a table. Check the second return
value to distinguish a parse error from a valid null.

## Work with paths and bytes

Write paths relative to the selected root, such as `images/title.png`.
Use `""` for the root of `stat` or `list`. Absolute paths, drive prefixes,
`..` components and embedded NULs are invalid. Native file access rejects
symlinks and Windows reparse points below the trusted root.

All operations in the table return [futures](lua-api.md#collect-a-future).
The right column is the value after `luna.await` succeeds.

| Operation | Result |
| --- | --- |
| `root:read(path)` | Immutable blob. `blob:size()` counts bytes and `blob:string()` copies them, including NULs. |
| `root:open(path)` | Seekable read stream |
| `root:stat(path)` | Table with `path`, `kind` (`"file"` or `"directory"`) and `size` in bytes |
| `root:list(path)` | Ordered array of immediate children with the same metadata |
| `root:write(path, string_or_blob)` | `true` after replacing the file and creating any missing parents |
| `root:remove(path)` | `true` after deleting one regular file. A missing file gives `not_found`. |

Writes use a temporary file in the destination directory. If replacement
fails, the old file survives. Existing readers keep their original data.
Atomic replacement provides no guarantee against power loss. Await each
write before submitting the next when order matters.

## Read part of a file

```lua
local stream = assert(luna.await(luna.fs.game:open("main.lua")))
local head = assert(luna.await(stream:read(64)))
print(head:size(), head:string())
local pos = assert(luna.await(stream:seek("set", 0)))
assert(pos == 0)
assert(luna.await(stream:close()))
```

- `read(n)` accepts an integer from 0 through 64 MiB and returns up to `n`
  bytes. A zero-length blob at end of file is a successful read.
- `seek(origin, offset)` takes a byte offset relative to `"set"` (start),
  `"cur"` (cursor) or `"end"`. The result is the new absolute byte position.
- `close()` is safe to repeat. The last owner also releases the stream.

Await each operation before starting another on the same cursor. Open a
second stream for independent reads. Reusing an open future shares the cursor.

## Load an image, font or sound

`root:ref(path)` synchronously validates the path without opening it. A load
through the reference sees the file at load time. To reuse specific bytes,
pass a blob from `read` instead. Loaders accept these two input types.
A plain string is ambiguous and raises a Lua error.

```lua
local game = luna.fs.game
local title = game:ref("images/title.png")
local image, width_or_error, height = luna.await(luna.assets:image(title))
if not image then error(width_or_error.message) end
local width = width_or_error
print("Title dimensions", width, height)
```

| Loader | Successful result | Next step |
| --- | --- | --- |
| `luna.assets:image(input)` | Image, width, height | [Draw the image as a shader](canvas.md#images-and-offscreen-canvases) |
| `luna.assets:font(input)` | `true` after registration | [Select the font by family](canvas.md#text) |
| `luna.assets:audio(input, options)` | Audio handle | [Choose a loading mode and attach a track](audio.md) |

The game filesystem has a 64 MiB raw data cache. Mutable roots bypass it.
Keep decoded assets you plan to reuse. Concurrent loads are independent.
A completed future also retains its results until released. Dropping a
pending future leaves the worker job running.

## Errors

An operational failure returns `nil, err`. Use `err.code` for decisions and
`err.message` for diagnostics. The table also contains `operation`, `path`
and `native_code`. For example, a missing optional save can be normal on the
first launch, while a missing shipped font indicates a packaging problem.

| Codes | Check |
| --- | --- |
| `not_found`, `invalid_path` | Root, path spelling and [mount order](game-archive.md#mount-order) |
| `not_a_file`, `is_directory`, `not_a_directory` | File versus directory at each path component |
| `permission_denied` | Writable root and access rights |
| `format_error`, `unsupported` | Data format, decoder and bundle revision |
| `io_error`, `budget_exceeded` | Native error details, storage availability and operation limits |

Invalid arguments, simultaneous operations on one stream and reading a
pending future's result raise Lua errors directly.
