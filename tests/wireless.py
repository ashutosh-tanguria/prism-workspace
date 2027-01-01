"""Exercise the packaged peer over real TLS without using a personal library."""
import hashlib
import json
from pathlib import Path
import runpy
import secrets
import socket
import sqlite3
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time

peer = runpy.run_path('scripts/prism-wireless')
g = peer['serve'].__globals__
def free_pair_port():
    for _ in range(50):
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.bind(('127.0.0.1', 0))
        port = u.getsockname()[1]
        try:
            t = socket.socket(); t.bind(('127.0.0.1', port)); t.close()
        except OSError:
            u.close(); continue
        u.close(); return port
    raise RuntimeError('no free port')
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
    listen_port = free_pair_port()
    g.update(HOME=home,STATE=state,PORT=listen_port)
    server = peer['serve'](root)
    # Untrusted LAN broadcast hint echoes only the pinned fingerprint prefix.
    udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); udp.settimeout(2)
    query = ('PRISM?' + server.pin[:16]).encode()
    udp.sendto(query, ('127.0.0.1', listen_port))
    reply, _ = udp.recvfrom(128)
    assert reply == query
    udp.close()
    key = secrets.token_hex(32)
    ctx = ssl.create_default_context(cafile=str(state/'cert.pem'))
    def join(client, **options):
        sock = ctx.wrap_socket(socket.create_connection(('127.0.0.1',server.server_address[1]),5),server_hostname='PRISM')
        assert hashlib.sha256(sock.getpeercert(True)).hexdigest()==server.pin
        stream = sock.makefile('rwb',buffering=0)
        sock.close()
        send(stream,token=server.invite,client=client,**options)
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

    # Names are relative to the paired library, with whole component matching.
    (root/'Notes-archive').mkdir()
    (root/'Notes-archive'/'old.txt').write_bytes(b'old')
    for paths in (['Notes'], ['Notes/one.txt']):
        with join(key, paths=paths) as s:
            assert json.loads(s.readline()) == {put['name']: sha}
            send(s, op='done')
            assert json.loads(s.readline()) is True
    with join(key, paths=['Unrelated']) as s:
        assert json.loads(s.readline()) == {}
        send(s, op='get', name=put['name'], base=sha, offset=0)
        assert not s.readline()
    (root/'Notes-archive'/'old.txt').unlink()
    (root/'Notes-archive').rmdir()
    # A fresh invitation is required for another device. A stale management
    # dialog must not overwrite other devices or resurrect a revoked peer.
    first = peer['active_peer'](key)
    second = secrets.token_hex(32)
    server.invite = secrets.token_hex(32)
    server.expiry = time.monotonic() + 300
    with join(second) as s:
        assert put['name'] in json.loads(s.readline())
        send(s, op='done')
        assert json.loads(s.readline()) is True
    peer['update_device'](first, 'Revoke access')
    peer['update_device'](first, 'Rename', 'Renamed')
    assert peer['active_peer'](second) and not peer['active_peer'](key)
    with join(key) as s:
        assert not s.readline()
    peer['update_device'](first, 'Restore trust')
    peer['update_device'](peer['active_peer'](second), 'Remove device')
    assert peer['active_peer'](key) and not peer['active_peer'](second)
    if '--paths-only' in sys.argv:
        server.shutdown()
        server.server_close()
        print('Loopback PS3 selective manifest and resume passed')
        sys.exit(0)

    # Full pinned TLS sync through the self-hosted opaque relay candidate.
    control_port, relay_port = free_pair_port(), free_pair_port()
    secret = secrets.token_hex(16)
    secret_file = Path(tmp)/'relay-secret'
    secret_file.write_text(secret + '\n')
    proc = subprocess.Popen([sys.executable, 'scripts/prism-relay', '--control-port', str(control_port),
                             '--port-range', f'{relay_port}-{relay_port}',
                             '--secret-file', str(secret_file)],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        server.relay_ready = threading.Event()
        g['start_relay'](server, f'127.0.0.1:{control_port}', secret)
        assert server.relay_ready.wait(5)
        rs = ctx.wrap_socket(socket.create_connection(('127.0.0.1', relay_port), 5),
                             server_hostname='PRISM')
        assert hashlib.sha256(rs.getpeercert(True)).hexdigest() == server.pin
        stream = rs.makefile('rwb', buffering=0)
        sock_close = rs
        sock_close.close()
        send(stream, token=server.invite, client=key)
        remote_files = json.loads(stream.readline())
        assert remote_files.get('lecture.pdf') == files['lecture.pdf']
        stream.close()
    finally:
        server.stop = True
        proc.terminate(); proc.wait(5)
    server.shutdown()
    server.server_close()
    print('Pinned peer, trust rejection, resume, download, page and ink, traversal passed')

# STUN discovers the public IPv4 address; the advertised TCP listener port must
# stay the configured PRISM port, never the unrelated ephemeral UDP mapping.
g = peer['serve'].__globals__
udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
udp.bind(('127.0.0.1', 0))
udp_port = udp.getsockname()[1]
cookie = 0x2112A442
def stun_responder():
    try:
        data, addr = udp.recvfrom(512)
        assert len(data) == 20 and data[:2] == b'\x00\x01'
        txid = data[8:20]
        value = b'\x00\x01' + struct.pack('>H', 4567 ^ (cookie >> 16)) + \
            bytes(a ^ b for a, b in zip(socket.inet_aton('203.0.113.7'), struct.pack('>I', cookie)))
        attr = struct.pack('>HH', 0x0020, len(value)) + value
        reply = struct.pack('>HHI', 0x0101, len(attr), cookie) + txid + attr
        udp.sendto(reply, addr)
    finally:
        udp.close()
t = threading.Thread(target=stun_responder, daemon=True)
t.start()
assert g['stun_public'](f'127.0.0.1:{udp_port}') == '203.0.113.7:4567'
t.join(3)

class FakeServer:
    pass
old_port = g['PORT']
g['PORT'] = 39471
fake = FakeServer()
fake.stop = False
fake.stun_ready = threading.Event()
fake.stun_candidate = None
# Drive one STUN refresh through start_stun against a fresh responder.
udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
udp.bind(('127.0.0.1', 0))
udp_port = udp.getsockname()[1]
t = threading.Thread(target=stun_responder, daemon=True)
t.start()
g['start_stun'](fake, f'127.0.0.1:{udp_port}')
assert fake.stun_ready.wait(3)
assert fake.stun_candidate == '203.0.113.7:39471', fake.stun_candidate
fake.stop = True
g['PORT'] = old_port
t.join(3)

# Self-hosted opaque relay v2 control authentication and byte splicing.
def free_port():
    s = socket.socket(); s.bind(('127.0.0.1', 0)); port = s.getsockname()[1]; s.close(); return port
control, session_port = free_port(), free_port()
secret = secrets.token_hex(16)
with tempfile.TemporaryDirectory() as tmp:
    secret_file = Path(tmp)/'secret'
    secret_file.write_text(secret + '\n')
    relay = subprocess.Popen([sys.executable, 'scripts/prism-relay', '--control-port', str(control),
                              '--port-range', f'{session_port}-{session_port}',
                              '--secret-file', str(secret_file)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        deadline = time.monotonic() + 5
        host = None
        for round_index in range(3):
            host = None
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                try:
                    host, hostname, public = peer['relay_connect'](f'127.0.0.1:{control}', secret)
                    break
                except Exception:
                    time.sleep(.05)
            assert host is not None and public == session_port
            host.settimeout(5)
            client = socket.create_connection(('127.0.0.1', session_port), 2)
            client.settimeout(5)
            host.sendall(b'opaque-host')
            assert client.recv(11) == b'opaque-host'
            client.sendall(b'hello')
            assert host.recv(5) == b'hello'
            client.close(); host.close()
            time.sleep(.05)
        try:
            peer['relay_connect'](f'127.0.0.1:{control}', '0'*32)
            raise AssertionError('relay accepted wrong secret')
        except Exception as error:
            assert not isinstance(error, AssertionError)
    finally:
        relay.terminate(); relay.wait(5)
print('STUN TCP candidate, relay authentication and splice passed')
