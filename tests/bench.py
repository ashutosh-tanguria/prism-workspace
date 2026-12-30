import os,subprocess as sp,time,sys,statistics,json,pathlib
def test(args):
 times=[]
 for i in range(6):
  start=time.monotonic()
  p=sp.Popen([sys.argv[1],*args],stdout=sp.DEVNULL,stderr=sp.DEVNULL)
  while sp.run(['xdotool','search','--onlyvisible','--all','--pid',str(p.pid),'--name','^PRISM$'],stdout=sp.DEVNULL).returncode:
   assert time.monotonic()-start<10; time.sleep(.006)
  times.append(round(1000*(time.monotonic()-start)))
  if i==5:
   def sample():
    d=dict(line.split(':',1) for line in open('/proc/%s/status'%p.pid))
    return [int(d[k].split()[0]) for k in ('VmRSS','VmHWM')]+[sum(map(int,open('/proc/%s/stat'%p.pid).read().split()[13:15]))]
   time.sleep(1.6);a=sample();time.sleep(2);b=sample()
   print(args, times, 'median',statistics.median(times),'RSS/peak KiB',b[:2],'2s ticks',b[2]-a[2],flush=True)
  p.terminate();p.wait()
for files in ([],['.dev/Samples/Orbit.pdf'],['.dev/Samples/'+p for p in ('Orbit.png','Plan.md','Orbit.pdf')]):test(files)
