// Single-use, foreground TLS sessions. Invitations never go into argv or history.
use super::*;
use openssl::{
    asn1::Asn1Time,
    hash::MessageDigest,
    pkey::PKey,
    rand::rand_bytes,
    sha::Sha256,
    ssl::*,
    x509::{X509, X509Name},
};
use prism::transport::{Direction, Protocol, Role, Transport};
use qrcodegen::{QrCode, QrCodeEcc};
use std::{
    io::{self, Read},
    net::{IpAddr, SocketAddr, TcpListener, TcpStream},
    time::{Duration, Instant},
};
pub(super) fn hex(x: &[u8]) -> String {
    x.iter().map(|b| format!("{b:02x}")).collect()
}
fn local(addr: IpAddr) -> bool {
    matches!(addr,IpAddr::V4(i) if i.is_private()||i.is_loopback()||matches!(i.octets(), [100,64..=127,_,_]))
}
fn tls(server: bool) -> Result<(SslContext, String)> {
    let mut b = SslContext::builder(SslMethod::tls())?;
    b.set_min_proto_version(Some(SslVersion::TLS1_3))?;
    let mut pin = String::new();
    if server {
        let group = openssl::ec::EcGroup::from_curve_name(openssl::nid::Nid::X9_62_PRIME256V1)?;
        let key = PKey::from_ec_key(openssl::ec::EcKey::generate(&group)?)?;
        let mut n = X509Name::builder()?;
        n.append_entry_by_text("CN", "PRISM temporary session")?;
        let n = n.build();
        let mut x = X509::builder()?;
        x.set_version(2)?;
        x.set_subject_name(&n)?;
        x.set_issuer_name(&n)?;
        x.set_pubkey(&key)?;
        let start = Asn1Time::days_from_now(0)?;
        let end = Asn1Time::days_from_now(1)?;
        x.set_not_before(&start)?;
        x.set_not_after(&end)?;
        x.sign(&key, MessageDigest::sha256())?;
        let cert = x.build();
        pin = hex(&cert.digest(MessageDigest::sha256())?);
        b.set_certificate(&cert)?;
        b.set_private_key(&key)?;
    }
    Ok((b.build(), pin))
}
fn line() -> Result<String> {
    let mut s = String::new();
    io::stdin().read_line(&mut s)?;
    Ok(s.trim().into())
}
fn stream(ctx: &SslContext, t: TcpStream, host: bool) -> Result<SslStream<TcpStream>> {
    t.set_read_timeout(Some(Duration::from_secs(10)))?;
    t.set_write_timeout(Some(Duration::from_secs(10)))?;
    let mut s = SslStream::new(Ssl::new(ctx)?, t)?;
    if host {
        s.accept()?
    } else {
        s.connect()?
    }
    Ok(s)
}
fn transfer(mut s: impl Read + Write, send: bool, path: &Path) -> Result<()> {
    #[cfg(not(test))]
    platform::deadline(7200);
    let mut hash = Sha256::new();
    let mut buf = [0u8; 65536];
    let mut ack = [0u8];
    let mut input = None;
    let mut output = None;
    let mut name = String::new();
    let size = if send {
        let f = platform::open_source(path)?;
        if !f.metadata()?.is_file() {
            return Err("Select a regular file".into());
        }
        let n = f.metadata()?.len();
        let name = path
            .file_name()
            .and_then(|n| n.to_str())
            .ok_or("Expected UTF-8 name")?;
        prism::validate_transfer(name, n)?;
        let file = name.as_bytes();
        s.write_all(&n.to_be_bytes())?;
        s.write_all(&[file.len() as u8])?;
        s.write_all(file)?;
        input = Some(f);
        n
    } else {
        let mut n = [0; 8];
        s.read_exact(&mut n)?;
        s.read_exact(&mut ack)?;
        let mut v = vec![0; ack[0] as usize];
        s.read_exact(&mut v)?;
        name = String::from_utf8(v)?;
        let n = u64::from_be_bytes(n);
        prism::validate_transfer(&name, n)?;
        fs::create_dir_all(path)?;
        output = Some(tempfile::NamedTempFile::new_in(path)?);
        n
    };
    let mut count = 0;
    let mut last = Instant::now();
    while count < size {
        let b = &mut buf[..(size - count).min(65536) as usize];
        if let Some(f) = &mut input {
            f.read_exact(b)?;
            s.write_all(b)?;
        } else {
            s.read_exact(b)?;
            output.as_mut().unwrap().write_all(b)?;
        }
        hash.update(b);
        count += b.len() as u64;
        if last.elapsed().as_millis() > 250 {
            println!(
                "Transferring {}%  •  {} MiB",
                count * 100 / size,
                count >> 20
            );
            last = Instant::now();
        }
    }
    if let Some(f) = output {
        let mut digest = [0; 32];
        s.read_exact(&mut digest)?;
        let expected = hash.finish();
        if digest != expected {
            return Err("Checksum mismatch".into());
        }
        f.as_file().sync_all()?;
        // Avoid silent clobber: if a file with the same name exists, detect duplicate
        // content (skip) or publish a numbered sibling copy cleanly.
        let mut final_name = name.clone();
        let target = path.join(&name);
        if target.exists() {
            let existing_hash = (|| -> std::io::Result<[u8; 32]> {
                let mut ef = File::open(&target)?;
                let mut h = Sha256::new();
                let mut chunk = [0u8; 65536];
                loop {
                    let n = ef.read(&mut chunk)?;
                    if n == 0 {
                        break;
                    }
                    h.update(&chunk[..n]);
                }
                Ok(h.finish())
            })();
            if existing_hash.ok() == Some(expected) {
                println!("Duplicate skipped • identical {name} already present");
                record_direct("Skipped duplicate", &name, size, &hex(&expected));
                s.write_all(b"K")?;
                return Ok(());
            }
            let p = Path::new(&name);
            let stem = p.file_stem().and_then(|v| v.to_str()).unwrap_or(&name);
            let ext = p.extension().and_then(|v| v.to_str()).unwrap_or("");
            let mut placed = false;
            for i in 1..=999 {
                let candidate = if ext.is_empty() {
                    format!("{stem} ({i})")
                } else {
                    format!("{stem} ({i}).{ext}")
                };
                if !path.join(&candidate).exists() {
                    final_name = candidate;
                    placed = true;
                    break;
                }
            }
            if !placed {
                return Err("Destination already has too many copies of this filename".into());
            }
        }
        f.persist_noclobber(path.join(&final_name))?;
        println!("Published {final_name}");
        record_direct("Received", &final_name, size, &hex(&expected));
        s.write_all(b"K")?;
    } else {
        let sum = hash.finish();
        s.write_all(&sum)?;
        s.read_exact(&mut ack)?;
        if ack != *b"K" {
            return Err("No receipt".into());
        }
        let sent_name = path.file_name().and_then(|n| n.to_str()).unwrap_or("file");
        record_direct("Sent", sent_name, size, &hex(&sum));
    }
    println!("Complete • {size} bytes verified");
    Ok(())
}

fn record_direct(direction: &str, name: &str, size: u64, sha: &str) {
    let base = std::env::var_os("XDG_DATA_HOME")
        .map(std::path::PathBuf::from)
        .or_else(|| {
            std::env::var_os("HOME").map(|h| std::path::PathBuf::from(h).join(".local/share"))
        });
    let Some(dir) = base.map(|b| b.join("prism")) else {
        return;
    };
    let _ = fs::create_dir_all(&dir);
    let journal = dir.join("connect-history.jsonl");
    let ts = std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    let entry = serde_json::json!({
        "time": ts, "direction": direction, "name": name, "size": size, "sha256": sha
    });
    let mut lines: Vec<String> = fs::read_to_string(&journal)
        .map(|s| s.lines().map(str::to_owned).collect())
        .unwrap_or_default();
    lines.push(entry.to_string());
    if lines.len() > 500 {
        let drop = lines.len() - 500;
        lines.drain(..drop);
    }
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        if let Ok(mut f) = fs::OpenOptions::new()
            .write(true)
            .create(true)
            .truncate(true)
            .mode(0o600)
            .open(&journal)
        {
            let _ = f.write_all((lines.join("\n") + "\n").as_bytes());
        }
    }
    #[cfg(not(unix))]
    {
        let _ = fs::write(&journal, lines.join("\n") + "\n");
    }
}
fn internet_endpoint(addr: SocketAddr) -> bool {
    let IpAddr::V4(ip) = addr.ip() else {
        return false;
    };
    let [a, b, c, _] = ip.octets();
    addr.port() >= 1024
        && !local(addr.ip())
        && !ip.is_link_local()
        && !ip.is_documentation()
        && a != 0
        && a < 224
        && !(a == 198 && matches!(b, 18 | 19))
        && !(a == 192 && b == 0 && c == 0)
}

pub fn start(a: &[String]) -> Result<()> {
    let wan = matches!(a.first().map(String::as_str), Some("host2w" | "join2w"));
    let advertised = if a.first().is_some_and(|v| v == "host2w") {
        let endpoint = a
            .get(5)
            .ok_or("Expected public endpoint")?
            .parse::<SocketAddr>()?;
        if !internet_endpoint(endpoint) {
            return Err("Use a public IPv4 address and port 1024–65535".into());
        }
        Some(endpoint)
    } else {
        None
    };
    let transport = DirectTls { wan, advertised };
    let role = match a.first().map(String::as_str) {
        Some("host" | "host2") if matches!(a.len(), 4 | 5) => Role::Host {
            bind: a[3].parse()?,
            qr: a.get(4).map(Path::new),
        },
        Some("host2w") if a.len() == 6 => Role::Host {
            bind: a[3].parse()?,
            qr: Some(Path::new(&a[4])),
        },
        Some("join" | "join2" | "join2w") if a.len() == 3 => Role::Join,
        _ => return Err("Invalid Connect role or arguments".into()),
    };
    let direction = match a[1].as_str() {
        "send" => Direction::Send,
        "receive" => Direction::Receive,
        _ => return Err("Invalid transfer direction".into()),
    };
    if wan || a[0].ends_with('2') {
        let channel = transport.approve(Protocol::ResumableV2, role, direction)?;
        return super::resume::transfer(channel, direction == Direction::Send, Path::new(&a[2]));
    }
    run(&transport, role, direction, Path::new(&a[2]))
}

fn run(provider: &impl Transport, role: Role<'_>, direction: Direction, path: &Path) -> Result<()> {
    let channel = provider.approve(Protocol::SingleFileV1, role, direction)?;
    transfer(channel, direction == Direction::Send, path)
}

struct DirectTls {
    wan: bool,
    advertised: Option<SocketAddr>,
}
impl Transport for DirectTls {
    type Channel = SslStream<TcpStream>;
    fn approve(
        &self,
        protocol: Protocol,
        role: Role<'_>,
        direction: Direction,
    ) -> Result<Self::Channel> {
        let version = if self.wan {
            "PR2W"
        } else if protocol == Protocol::ResumableV2 {
            "PR2"
        } else {
            "PR1"
        };
        platform::deadline(120);
        let send = direction == Direction::Send;
        let (ctx, pin) = tls(matches!(role, Role::Host { .. }))?;
        let s = if let Role::Host { bind, qr } = role {
            if !local(bind) {
                return Err("Choose a private IPv4 address".into());
            }
            let l = TcpListener::bind((bind, self.advertised.map_or(0, |ep| ep.port())))?;
            let mut random = [0u8; 24];
            rand_bytes(&mut random)?;
            let token = hex(&random);
            let code = format!(
                "{version}|{}|{pin}|{token}|{}",
                self.advertised.unwrap_or(l.local_addr()?),
                if send { "S" } else { "R" }
            );
            if let Some(file) = qr {
                let qr =
                    QrCode::encode_text(&code, QrCodeEcc::Medium).map_err(|_| "QR too long")?;
                let mut f = File::create_new(file)?;
                let w = (qr.size() + 8) * 4;
                writeln!(f, "P5\n{w} {w}\n255")?;
                let mut data = Vec::new();
                for y in 0..w {
                    for x in 0..w {
                        data.push(if qr.get_module(x / 4 - 4, y / 4 - 4) {
                            0
                        } else {
                            255
                        })
                    }
                }
                f.write_all(&data)?;
            }
            println!("Invite {code}");
            // Only broadcast the service and public certificate hint, never the invitation.
            if !self.wan && bind.is_ipv4() && !bind.is_loopback() {
                let hint = format!("PRISM-NEARBY/1 {}", &pin[..12]);
                std::thread::spawn(move || {
                    if let Ok(udp) = std::net::UdpSocket::bind((bind, 0)) {
                        let _ = udp.set_broadcast(true);
                        for _ in 0..60 {
                            let _ = udp.send_to(hint.as_bytes(), "255.255.255.255:48731");
                            std::thread::sleep(Duration::from_secs(2));
                        }
                    }
                });
            }
            let mut peer = None;
            for _ in 0..6 {
                let (t, addr) = l.accept()?;
                if !local(addr.ip()) && !(self.wan && addr.is_ipv4()) {
                    continue;
                }
                if let Ok(mut c) = stream(&ctx, t, true) {
                    let mut secret = [0; 48];
                    if c.read_exact(&mut secret).is_ok()
                        && openssl::memcmp::eq(&secret, token.as_bytes())
                    {
                        peer = Some(c);
                        break;
                    }
                }
            }
            let mut s = peer.ok_or("Too many attempts")?;
            let mut rnd = [0; 4];
            rand_bytes(&mut rnd)?;
            s.write_all(&rnd)?;
            println!("Approve {:06}", u32::from_be_bytes(rnd) % 1000000);
            platform::wait_for_input(s.get_ref())?;
            if line()? != "yes" {
                return Err("Declined".into());
            }
            s.write_all(b"Y")?;
            s
        } else {
            let code = line()?;
            let p: Vec<_> = code.split('|').collect();
            if p.len() != 5
                || p[0] != version
                || p[3].len() != 48
                || p[4] != (if send { "R" } else { "S" })
            {
                return Err("Invitation or direction mismatch".into());
            }
            let addr: SocketAddr = p[1].parse()?;
            if (self.wan && !internet_endpoint(addr)) || (!self.wan && !local(addr.ip())) {
                return Err("Invitation address does not match the network mode".into());
            }
            let mut s = stream(
                &ctx,
                TcpStream::connect_timeout(&addr, Duration::from_secs(8))?,
                false,
            )?;
            let cert = s.ssl().peer_certificate().ok_or("No certificate")?;
            if hex(&cert.digest(MessageDigest::sha256())?) != p[2] {
                return Err("Peer certificate mismatch".into());
            }
            s.write_all(p[3].as_bytes())?;
            let mut rnd = [0; 4];
            s.read_exact(&mut rnd)?;
            println!("Compare {:06}", u32::from_be_bytes(rnd) % 1000000);
            s.get_ref()
                .set_read_timeout(Some(Duration::from_secs(120)))?;
            let mut ok = [0];
            s.read_exact(&mut ok)?;
            if ok != *b"Y" {
                return Err("Declined".into());
            }
            s
        };
        s.get_ref()
            .set_read_timeout(Some(Duration::from_secs(30)))?;
        Ok(s)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    struct Replay(Vec<u8>);
    impl Transport for Replay {
        type Channel = Cursor<Vec<u8>>;
        fn approve(
            &self,
            protocol: Protocol,
            role: Role<'_>,
            direction: Direction,
        ) -> Result<Self::Channel> {
            assert_eq!(
                (protocol, role, direction),
                (Protocol::SingleFileV1, Role::Join, Direction::Receive)
            );
            Ok(Cursor::new(self.0.clone()))
        }
    }

    #[test]
    fn receive_publication_requires_complete_verified_unique_file() -> Result<()> {
        let root = tempfile::tempdir()?;
        let dest = root.path().join("data");
        let mut frame = 3u64.to_be_bytes().to_vec();
        frame.extend_from_slice(b"\x04dataabc");
        let receive = |bytes| run(&Replay(bytes), Role::Join, Direction::Receive, root.path());
        assert!(receive(frame.clone()).is_err());
        let mut broken = frame.clone();
        broken.extend_from_slice(&[0; 32]);
        assert!(receive(broken).is_err());
        assert_eq!(root.path().read_dir()?.count(), 0);
        frame.extend_from_slice(&openssl::sha::sha256(b"abc"));
        receive(frame.clone())?;
        assert_eq!(fs::read(&dest)?, b"abc");
        fs::write(&dest, b"existing")?;
        assert!(receive(frame).is_err());
        assert_eq!(fs::read(&dest)?, b"existing");
        assert_eq!(root.path().read_dir()?.count(), 1);
        Ok(())
    }
}
