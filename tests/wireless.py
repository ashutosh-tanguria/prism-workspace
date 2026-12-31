"""Exercise the packaged peer over real TLS without using a personal library."""
import hashlib
import json
from pathlib import Path
import runpy
import secrets
import socket
import sqlite3
import ssl
import tempfile

peer = runpy.run_path('scripts/prism-wireless')
with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp)
    state = home/'wireless'
    state.mkdir()
    root = home/'library'
    root.mkdir()
    original = root/'lecture.pdf'
    original.write_bytes(b'lecture')
    (root/'outside').symlink_to(home/'workspace.sqlite')
    with sqlite3.connect(home/'workspace.sqlite') as db:
        db.execute('create table state(k text primary key,v text,t integer)')
    peer['serve'].__globals__.update(HOME=home,STATE=state,PORT=0)
    server = peer['serve'](root)
    key = secrets.token_hex(32)
    ctx = ssl.create_default_context(cafile=str(state/'cert.pem'))
    def join(client):
        sock = ctx.wrap_socket(socket.create_connection(('127.0.0.1',server.server_address[1]),5),server_hostname='PRISM')
        assert hashlib.sha256(sock.getpeercert(True)).hexdigest()==server.pin
        stream = sock.makefile('rwb',buffering=0)
        sock.close()
        send(stream,token=server.invite,client=client)
        return stream
    def send(stream, **fields):
        stream.write(json.dumps(fields).encode()+b'\n')
    data = secrets.token_bytes(150000)
    sha = hashlib.sha256(data).hexdigest()
    put = dict(op='put',name='Notes/one.txt',size=len(data),hash=sha,base='')
    with join(key) as s:
        files = json.loads(s.readline())
        assert list(files)==['lecture.pdf']
        send(s,**put)
        assert s.readline()==b'0\n'
        s.write(data[:70000])
    with join(secrets.token_hex(32)) as s:
        assert not s.readline()
    with join(key) as s:
        assert json.loads(s.readline())==files
        send(s,**put)
        offset = int(s.readline())
        assert 0 < offset <= 70000, offset
        s.write(data[offset:])
        assert s.readline()==b'true\n'
        send(s,op='get',name=put['name'],offset=5000,base=sha)
        assert int(s.readline())==len(data)
        buf = bytearray()
        while len(buf)<len(data)-5000:
            buf.extend(s.read(65536))
        assert buf==data[5000:]
        for i in range(2):
            send(s,op='read',name=original.name,base=files[original.name],previous=0,page=3,ink={'2':[[False,1,2,3,4]]})
            assert json.loads(s.readline())=={'page':3,'ink':{'2':[[False,1,2,3,4]]}}
        send(s,op='read',name=original.name,base=files[original.name],previous=3,page=4,
             prior={'2':[[False,1,2,3,4]]},ink={'2':[[True,5,6,7,8]]})
        assert json.loads(s.readline())=={'page':4,'ink':{'2':[[True,5,6,7,8]]}}
        send(s,op='get',name='../workspace.sqlite',base='',offset=0)
        assert not s.readline()
    assert (root/put['name']).read_bytes()==data
    server.shutdown()
    server.server_close()
    print('Pinned peer, trust rejection, resume, download, page and ink, traversal passed')
