# Luna

Luna runs Lua games on Linux, Windows and Android. A game can start as a
single `main.lua` file. The same code can run from a `.luna` bundle with its
fonts, images and audio.

[Run a demo](#run-a-demo) · [Make a game](#make-a-game) · [Package it](#ship-the-same-game) · [Browse all guides](#guides)

Luna embeds LuaJIT. Scripts draw on a 2D canvas with Skia (Vulkan) or
Blend2D (CPU), receive SDL3 input and play audio through SDL3_mixer. A script
can sleep between touches or request a new frame for each animation step.

## Run a demo

[Build the desktop tools](docs/building.md) or [open the Android launcher](android/README.md).
From the repository root, run the desktop build with the included icon demo.

```sh
./build/luna --root test/demo --script icon_animation.lua
```

On Windows, use `.\build\luna.exe` with the same arguments. A disk turns into
a crescent over 3.3 seconds. Click, tap or press **R** to replay. Press
**Escape** to close. The [demo walkthrough](test/demo/icon_animation.md)
shows where the animation, scaling and input live.

## Make a game

Create a directory called `hello` at the repository root. Save this as
`hello/game.json`. Give your game a unique, stable [ID](docs/game-archive.md#gamejson).
Luna uses it to select the game's save and cache directories.

```json
{
  "id": "org.example.hello",
  "entry": "main.lua"
}
```

Save this as `hello/main.lua`. The square changes color once per tap or left
click. Resize the window to see it stay centered.

```lua
local luna = require("luna")

luna.start(function()
  local bright = false
  while true do
    for _, e in ipairs(luna.input.poll_events()) do
      if e.type == "quit" then return end
      if e.type == "finger_down"
          or (e.type == "mouse_button_down" and e.button == "left") then
        bright = not bright
      end
    end

    local frame = luna.acquire_frame()
    if frame then
      local w, h = frame:size()
      local side = math.min(w, h) / 3
      frame:clear(0xFF192338)
      frame:draw_rect((w - side) / 2, (h - side) / 2, side, side,
                      {shader = bright and 0xFFFFCB65 or 0xFF78D5CF})
      luna.present(frame)
      luna.wait(luna.input_event)
    else
      luna.wait(luna.display_event, luna.input_event)
    end
  end
end)
```

Run from the directory containing `hello` and `build`.

```sh
./build/luna --root hello
```

Each pass drains the input queue and draws the current state. Once the frame
is visible, the task sleeps until input or a window event arrives. If Luna
cannot supply a frame yet, the task also listens for the next display opportunity.

## Ship the same game

Close the game before packaging. Choose a fresh output name outside `hello`.

```sh
./build/luna_pack create hello hello.luna
./build/luna_pack verify hello.luna
./build/luna --root hello.luna
```

You can also open `hello.luna` on [Android](android/README.md). Only run games
you trust. Bundles contain executable Lua code.

## Guides

| I want to… | Start here |
| --- | --- |
| Install dependencies or choose a renderer | [Desktop builds](docs/building.md) · [Android builds](android/README.md#build-the-apk) |
| Run tasks, wait for a timer or handle failures | [Lua runtime](docs/lua-api.md) |
| Handle taps, keys, text and gamepads | [Input](docs/input.md) |
| Animate, resize or fit a scene to a window | [Frames and layout](docs/presentation.md) |
| Draw shapes, images and text | [Canvas](docs/canvas.md) · [Filters](docs/filters.md) |
| Load assets, save progress or play music | [Files and assets](docs/fs-assets.md) · [Audio](docs/audio.md) |
| Make and cancel HTTP or HTTPS requests | [HTTP](docs/http.md) |
| Split a game across bundles | [Manifests and packaging](docs/game-archive.md) · [Binary format](docs/archive-format.md) |
| Change the engine or add a regression | [Source map and lifecycle](docs/architecture.md) · [Testing](docs/testing.md) |
