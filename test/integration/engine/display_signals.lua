local l=require('luna')
local signals=0
l.start(function()
  for i=1,3 do
    assert(l.wait(l.display_event)==1)
    local target,interval,sequence,skipped,observed=l.display_timing()
    assert(target>observed and interval>0 and interval<1)
    assert(sequence==i and skipped>=0)
    signals=signals+1
  end
end)
l.start(function()
  assert(l.wait(l.display_event)==1)
  assert(signals==0 or signals==1) -- broadcast order is unspecified
  local _,_,sequence=l.display_timing();assert(sequence==1)
  -- Input-like events can wake a task without waiting for a display interval.
  local e=l.make_event()
  l.start(function()e:signal()end)
  assert(l.wait(e,l.display_event)==1)
  assert(l.wait(l.display_event)==1)
  local _,_,next_sequence=l.display_timing()
  assert(next_sequence==2)
end)
