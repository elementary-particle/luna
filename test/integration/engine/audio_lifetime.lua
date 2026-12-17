local l = require('luna')
local function u32(n)
  return string.char(n % 256, math.floor(n/256) % 256, math.floor(n/65536) % 256, math.floor(n/16777216) % 256)
end
local pcm = string.rep(string.char(128), 800)
local wav = 'RIFF' .. u32(36 + #pcm) .. 'WAVEfmt ' .. u32(16)
  .. string.char(1,0,1,0) .. u32(8000) .. u32(8000) .. string.char(1,0,8,0)
  .. 'data' .. u32(#pcm) .. pcm
l.start(function()
  local fs = l.fs.user
  assert(l.await(fs:write('sound.wav', wav)))
  local streamed = assert(l.await(l.assets:audio(fs:ref('sound.wav'), {mode='stream'})))
  -- A loaded stream pins its opened file, not its mutable path.
  assert(l.await(fs:write('sound.wav', 'no longer an audio file')))
  local a, b = l.audio.track_create(), l.audio.track_create()
  l.audio.track_set(a, streamed)
  l.audio.track_set(b, streamed)
  streamed = nil
  collectgarbage()
  l.audio.track_play(a)
  l.audio.track_play(b)
  assert(l.audio.track_playing(a) and l.audio.track_playing(b))
  local stopped = false
  local stop_event = l.audio.track_stop_event(a)
  l.start(function() l.wait(stop_event); stopped = true end)
  l.audio.track_pause(a)
  l.audio.track_pause(a) -- Repeated pause is harmless.
  assert(l.audio.track_paused(a) and not l.audio.track_playing(a))
  assert(not l.audio.track_paused(b) and l.audio.track_playing(b))
  local _, paused_wait = l.after(0.2)
  l.wait(paused_wait)
  assert(l.audio.track_paused(a) and not l.audio.track_playing(b) and not stopped)
  l.audio.track_resume(a)
  assert(not l.audio.track_paused(a) and l.audio.track_playing(a))
  assert(not pcall(l.audio.track_pause, 999999))
  assert(not pcall(l.audio.track_resume, 999999))
  assert(not pcall(l.audio.track_paused, 999999))
  local _, done = l.after(0.2)
  l.wait(done)
  assert(not l.audio.track_playing(a) and not l.audio.track_playing(b) and stopped)
  l.audio.track_destroy(a)
  l.audio.track_destroy(b)
  collectgarbage()
  assert(l.await(fs:write('sound.wav', wav)))
  local bytes = assert(l.await(fs:read('sound.wav')))
  for _, mode in ipairs({'memory', 'decode', 'stream'}) do
    local sound = assert(l.await(l.assets:audio(bytes, {mode=mode})))
    local track = l.audio.track_create()
    l.audio.track_set(track, sound)
    sound:destroy() -- pinned by track until detached
    l.audio.track_play(track)
    l.audio.track_destroy(track)
  end
  assert(l.await(fs:remove('sound.wav')))
  -- Shutdown must release completed-but-unclaimed resources before mixer teardown.
  l.assets:audio(bytes)
  l.assets:audio(bytes, {mode='stream'})
end)
