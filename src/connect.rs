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
use qrcodegen::{QrCode, QrCodeEcc};
use std::{
    io::{self, Read},
    net::{IpAddr, SocketAddr, TcpListener, TcpStream},
    os::unix::fs::OpenOptionsExt,
    time::{Duration, Instant},
};
fn hex(x: &[u8]) -> String {
    x.iter().map(|b| format!("{b:02x}")).collect()
}
fn local(addr: IpAddr) -> bool {
    matches!(addr,IpAddr::V4(i) if i.is_private()||i.is_loopback())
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
// An approval belongs to exactly one live peer. Observe TCP close even when
// the user has not answered the host prompt. The session alarm still applies.
fn await_approval(stream: &SslStream<TcpStream>) -> Result<()> {
    use std::os::fd::AsRawFd;
    let mut watched = [
        libc::pollfd {
            fd: libc::STDIN_FILENO,
            events: libc::POLLIN,
            revents: 0,
        },
        libc::pollfd {
            fd: stream.get_ref().as_raw_fd(),
            events: libc::POLLRDHUP,
            revents: 0,
        },
    ];
    // SAFETY: watched is an initialized, writable array for the whole synchronous call.
    if unsafe { libc::poll(watched.as_mut_ptr(), watched.len() as _, -1) } < 0 {
        return Err(std::io::Error::last_os_error().into());
    }
    if watched[1].revents != 0 {
        return Err("Peer disconnected before approval".into());
    }
    if watched[0].revents & libc::POLLIN == 0 || line()? != "yes" {
        return Err("Declined".into());
    }
    Ok(())
}
fn transfer(mut s: SslStream<TcpStream>, send: bool, path: &Path) -> Result<()> {
    unsafe {
        libc::alarm(7200);
    }
    let mut hash = Sha256::new();
    let mut buf = [0u8; 65536];
    let mut ack = [0u8];
    let mut input = None;
    let mut output = None;
    let mut name = String::new();
    let size = if send {
        let f = File::options()
            .read(true)
            .custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK)
            .open(path)?;
        if !f.metadata()?.is_file() {
            return Err("Select a regular file".into());
        }
        let n = f.metadata()?.len();
        let file = path.file_name().unwrap().as_encoded_bytes();
        if file.len() > 255 {
            return Err("Long file name".into());
        }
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
        if name.is_empty()
            || name.starts_with('.')
            || name.contains(['/', '\\'])
            || name.chars().any(char::is_control)
        {
            return Err("Invalid name".into());
        }
        let n = u64::from_be_bytes(n);
        if n > 16 << 30 {
            return Err("16 GiB limit".into());
        }
        fs::create_dir_all(path)?;
        output = Some(tempfile::NamedTempFile::new_in(path)?);
        n
    };
    let mut count = 0;
    let mut last = Instant::now();
    while count < size {
        let b = &mut buf[..65536.min((size - count) as usize)];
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
        if digest != hash.finish() {
            return Err("Checksum mismatch".into());
        }
        f.as_file().sync_all()?;
        f.persist_noclobber(path.join(name))?;
        s.write_all(b"K")?;
    } else {
        s.write_all(&hash.finish())?;
        s.read_exact(&mut ack)?;
        if ack != *b"K" {
            return Err("No receipt".into());
        }
    }
    println!("Complete • {size} bytes verified");
    Ok(())
}
pub fn start(a: &[String]) -> Result<()> {
    unsafe {
        libc::alarm(120);
    }
    let host = a[0] == "host";
    let send = a[1] == "send";
    let path = Path::new(&a[2]);
    let (ctx, pin) = tls(host)?;
    let s = if host {
        let bind: IpAddr = a[3].parse()?;
        if !local(bind) {
            return Err("Choose a private IPv4 address".into());
        }
        let l = TcpListener::bind((bind, 0))?;
        let mut random = [0u8; 24];
        rand_bytes(&mut random)?;
        let token = hex(&random);
        let code = format!(
            "PR1|{}|{pin}|{token}|{}",
            l.local_addr()?,
            if send { "S" } else { "R" }
        );
        if let Some(file) = a.get(4) {
            let qr = QrCode::encode_text(&code, QrCodeEcc::Medium).map_err(|_| "QR too long")?;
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
        let mut peer = None;
        for _ in 0..6 {
            let (t, addr) = l.accept()?;
            if !local(addr.ip()) {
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
        await_approval(&s)?;
        s.write_all(b"Y")?;
        s
    } else {
        let code = line()?;
        let p: Vec<_> = code.split('|').collect();
        if p.len() != 5
            || p[0] != "PR1"
            || p[3].len() != 48
            || p[4] != (if send { "R" } else { "S" })
        {
            return Err("Invitation or direction mismatch".into());
        }
        let addr: SocketAddr = p[1].parse()?;
        if !local(addr.ip()) {
            return Err("LAN only".into());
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
    transfer(s, send, path)
}
