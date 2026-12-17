#!/usr/bin/env python3
"""Summarize successful Vulkan presentation cadence from a Tracy capture.

QueuePresent return timestamps closely precede the default frame markers.
These are application presentation requests, not compositor scanout timestamps.
"""
import argparse
import csv
import json
from pathlib import Path
import statistics
import subprocess

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('capture', type=Path)
p.add_argument('--period-ms', type=float, required=True)
p.add_argument('--warmup', type=float, default=5)
p.add_argument('--exporter', type=Path, default=Path('../third_party/tracy/csvexport/build/tracy-csvexport'))
a=p.parse_args()
out=a.capture.parent
cpu=out/'cpu.csv'
with cpu.open('w') as f:
    subprocess.run([str(a.exporter.resolve()), '-u', str(a.capture)], stdout=f, check=True)
rows=list(csv.DictReader(cpu.open()))
presents=[r for r in rows if r['name']=='QueuePresent']
if len(presents)<2: raise SystemExit('No presentation events; capture is not a usable pacing sample')
end=lambda r: (int(r['ns_since_start'])+int(r['exec_time_ns']))/1e6
start=min(end(r) for r in presents)+a.warmup*1000
presents=sorted((r for r in presents if end(r)>=start),key=end)
times=[end(r) for r in presents]
intervals=[b-a for a,b in zip(times,times[1:])]
def stats(values):
    values=sorted(values)
    def q(f):
        x=(len(values)-1)*f
        lo=int(x);hi=min(lo+1,len(values)-1)
        return values[lo]+(values[hi]-values[lo])*(x-lo)
    return dict(mean=statistics.mean(values),p50=q(.5),p95=q(.95),p99=q(.99),max=max(values))
report={'capture':str(a.capture), 'warmup_seconds':a.warmup,
        'frames':len(times), 'measured_seconds':(times[-1]-times[0])/1000,
        'fps':(len(times)-1)*1000/(times[-1]-times[0]),
        'interval_ms':stats(intervals),
        'late_intervals':sum(v>a.period_ms*1.5 for v in intervals),
        'short_intervals':sum(v<a.period_ms*.5 for v in intervals),
        'nominal_period_ms':a.period_ms}
report['cpu_ms']={}
for name in ['PresentCanvas','BeginFrame','EndFrame','QueuePresent','WaitQueueIdle','SubmitRender','Lua']:
    values=[int(r['exec_time_ns'])/1e6 for r in rows if r['name']==name and int(r['ns_since_start'])/1e6>=start]
    if values: report['cpu_ms'][name]=stats(values)
(out/'summary.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
