# Play audio

A sound holds loaded audio. A track controls one playback position, gain and
pause state. Attach the same sound to two tracks to play overlapping effects.
Use `luna.assets:audio` to load and `luna.audio` functions to play.

## Play a clip once

Place a short WAV at `sounds/bell.wav` in the game. This complete entry file
plays it at half gain and exits when playback stops.

```lua
local luna = require("luna")
local audio = luna.audio

luna.start(function()
  local file = luna.fs.game:ref("sounds/bell.wav")
  local sound, err = luna.await(luna.assets:audio(file, {mode = "decode"}))
  if not sound then error(err.message) end

  local track = audio.track_create()
  audio.track_set(track, sound)
  audio.track_set_gain(track, 0.5)
  local stopped = audio.track_stop_event(track)
  audio.track_play(track)
  while audio.track_playing(track) or audio.track_paused(track) do
    local _, recheck = luna.after(1)
    luna.wait(stopped, recheck)
  end
  audio.track_destroy(track)
  sound:destroy()
end)
```

Get the event before starting a short clip. A stop notification only wakes
current [waiters](lua-api.md#wait-for-the-first-event). The timer lets the
task recheck playback if the clip ends between the state check and the wait.
For a paused or looping track, also handle shutdown so a playback task cannot
keep the game alive indefinitely.

## Choose a loading mode

`luna.assets:audio(input, {mode = "stream"})` takes a [file reference or blob](fs-assets.md#load-an-image-font-or-sound).
Format validation happens during loading. Attaching the result with
`track_set` runs synchronously, including stream decoder setup.

| Mode | What stays in memory | Typical use |
| --- | --- | --- |
| `"memory"` (default) | Encoded data, decoded during playback | General audio |
| `"decode"` | Decoded samples | Short sounds played often |
| `"stream"` | An open source with independent cursors for attached tracks | Long music or dialogue |

Stream from a file reference to avoid loading a whole file into a blob.
Replacing a file after the stream has opened leaves playback on the original
source. Each track retains its sound until you attach a replacement or destroy
the track. `sound:destroy()` prevents new attachments and defers release while
tracks still use the sound.

## Control a track

These examples assume `audio = luna.audio` and a track with a sound attached.

```lua
audio.track_play(track, {loops = -1, fade_in_ms = 200})
audio.track_pause(track)
assert(audio.track_paused(track))
audio.track_resume(track)
audio.track_stop(track, 300)
```

| Call | Effect |
| --- | --- |
| `track_create()` | Return a numeric track ID. |
| `track_set(track, sound)` | Attach a loaded sound. |
| `track_play(track, options)` | Start playback. Omit options to play once. `loops` counts extra repeats, with `-1` for indefinite playback. `fade_in_ms` defaults to zero. |
| `track_pause(track)`, `track_resume(track)` | Preserve position. Repeating either operation is harmless. |
| `track_stop(track, fade_out_ms)` | Request a stop. Omit the duration to stop immediately. |
| `track_stop_event(track)` | Get the event signaled when playback stops. A pause leaves it unsignaled. |
| `track_set_gain(track, gain)`, `set_mixer_gain(gain)` | Set nonnegative gain for one track or the whole mixer. `0` mutes and `1` gives unity gain. |
| `track_destroy(track)` | Release this track and its attachment. Repeating destruction is harmless. Other controls reject unknown IDs. |

**A paused track returns false from `track_playing`.** Check `track_paused`
before treating silence as completion. In a pause menu, pause the relevant
tracks explicitly. Suspending a Lua task leaves playback running.

The [audio integration test](../test/integration/engine/audio_lifetime.lua)
demonstrates shared sounds, independent playback and source replacement.
