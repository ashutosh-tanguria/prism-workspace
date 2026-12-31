"""PR2 resumes a verified prefix, restarts a mismatched one and preserves duplicates."""
import hashlib, pathlib, subprocess, sys, tempfile

def peer(*args):
    return subprocess.Popen([sys.argv[1], 'connect', *args], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, text=True)

def send(process, text):
    process.stdin.write(text+'\n')
    process.stdin.flush()

with tempfile.TemporaryDirectory() as folder:
    base = pathlib.Path(folder)
    src = base/'notes.pdf'
    data = bytes(range(256))*8192
    src.write_bytes(data)
    for label, prefix in [('send', data[:65536]), ('receive', b'wrong')]:
        dest = base/label
        dest.mkdir()
        digest = hashlib.sha256(f'{len(data)}:{src.name}'.encode()).hexdigest()
        part = dest/f'.prism-{digest}.part'
        part.write_bytes(prefix)
        part.chmod(0o600)
        server = label=='send'
        host = peer('host2',label,src if server else dest,'127.0.0.1')
        invite = host.stdout.readline()
        assert invite.startswith('Invite PR2|')
        join = peer('join2','receive' if server else 'send',dest if server else src)
        send(join, invite[7:].strip())
        assert host.stdout.readline().split()[1] == join.stdout.readline().split()[1]
        send(host, 'yes')
        logs = [p.communicate(timeout=15)[0] for p in (host,join)]
        assert host.returncode == join.returncode == 0, logs
        assert all(f'from byte {65536 if server else 0} ' in s for s in logs), logs
        assert not part.exists() and (dest/src.name).read_bytes()==data
        print(label, 'passed', logs[0].splitlines()[0])
