import subprocess as sp, tempfile, pathlib, time, sys, hashlib
exe=sys.argv[1]
def peer(*args):
 return sp.Popen([sys.argv[2] if len(sys.argv)>2 and args[0]=='join' else exe,'connect',*args],stdin=sp.PIPE,stdout=sp.PIPE,text=True)
def write(p,t):
 p.stdin.write(t+'\n');p.stdin.flush()
with tempfile.TemporaryDirectory() as tmp:
 root=pathlib.Path(tmp);src=root/'α.bin';src.write_bytes(bytes(range(256))*131072)
 for direction in ('send','receive'):
  dst=root/direction
  a,b=(src,dst) if direction=='send' else (dst,src)
  h=peer('host',direction,a,'127.0.0.1',root/(direction+'.pgm'))
  line=h.stdout.readline()
  assert line.startswith('Invite '),line[:7]
  invitation=line[7:].strip()
  op='receive' if direction=='send' else 'send'
  wrong=peer('join',op,b);pieces=invitation.split('|');pieces[2]='0'*64;write(wrong,'|'.join(pieces))
  assert wrong.wait(timeout=5)!=0 and not dst.exists()
  j=peer('join',op,b);write(j,invitation)
  x,y=h.stdout.readline(),j.stdout.readline()
  assert x.startswith('Approve ') and y.startswith('Compare ') and x.split()[1]==y.split()[1],(x,y)
  assert not dst.exists()
  start=time.monotonic();write(h,'yes')
  assert h.wait(timeout=15)==0 and j.wait(timeout=15)==0
  print(direction,'32 MiB',round(time.monotonic()-start,3),'s')
  assert src.read_bytes()==(dst/src.name).read_bytes()
  replay=peer('join',op,b);write(replay,invitation)
  assert replay.wait(timeout=5)!=0
 # A joiner that leaves while approval is pending must not leave the host listening.
 h=peer('host','send',src,'127.0.0.1',root/'disconnect.pgm')
 invitation=h.stdout.readline()[7:].strip()
 j=peer('join','receive',root/'cancelled')
 write(j,invitation)
 assert h.stdout.readline().startswith('Approve ') and j.stdout.readline().startswith('Compare ')
 j.terminate()
 j.wait(timeout=5)
 assert h.wait(timeout=5)!=0 and not (root/'cancelled').exists()
