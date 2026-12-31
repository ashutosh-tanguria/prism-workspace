// PR2 uses the approved TLS channel. A receiver advertises an offset only.
// The sender must prove its prefix matches before we append anything.
use super::{File, Path, Result, fs, platform};
use openssl::sha::{Sha256, sha256};
use std::{
    io::{Read, Seek, Write},
    os::unix::fs::{MetadataExt, OpenOptionsExt},
};

fn copy_hash(
    src: &mut impl Read,
    dst: &mut impl Write,
    mut n: u64,
    hash: &mut Sha256,
) -> Result<()> {
    let mut buf = [0u8; 65536];
    while n > 0 {
        let size = n.min(buf.len() as u64) as usize;
        let count = src.read(&mut buf[..size])?;
        if count == 0 {
            return Err("Interrupted • reconnect with the same file".into());
        }
        dst.write_all(&buf[..count])?;
        hash.update(&buf[..count]);
        n -= count as u64;
    }
    Ok(())
}
pub fn transfer(mut s: impl Read + Write, send: bool, path: &Path) -> Result<()> {
    #[cfg(not(test))]
    platform::deadline(7200);
    let mut hash = Sha256::new();
    let mut num = [0; 8];
    let mut byte = [0];
    let mut digest = [0; 32];
    if send {
        let mut f = platform::open_source(path)?;
        let meta = f.metadata()?;
        if !meta.is_file() {
            return Err("Select a regular file".into());
        }
        let n = meta.len();
        let name = path
            .file_name()
            .and_then(|x| x.to_str())
            .ok_or("Invalid name")?;
        prism::validate_transfer(name, n)?;
        s.write_all(&n.to_be_bytes())?;
        s.write_all(&[name.len() as u8])?;
        s.write_all(name.as_bytes())?;
        s.read_exact(&mut num)?;
        let offset = u64::from_be_bytes(num);
        if offset > n {
            return Err("Invalid offset".into());
        }
        copy_hash(&mut f, &mut std::io::sink(), offset, &mut hash)?;
        s.write_all(&hash.clone().finish())?;
        s.read_exact(&mut byte)?;
        let start = match byte[0] {
            1 => offset,
            0 => {
                f.rewind()?;
                hash = Sha256::new();
                0
            }
            _ => return Err("Invalid resume reply".into()),
        };
        println!("Sending from byte {start} of {n}");
        copy_hash(&mut f, &mut s, n - start, &mut hash)?;
        s.write_all(&hash.finish())?;
        s.read_exact(&mut byte)?;
        if byte != *b"K" {
            return Err("No receipt".into());
        }
    } else {
        s.read_exact(&mut num)?;
        let n = u64::from_be_bytes(num);
        s.read_exact(&mut byte)?;
        let mut name = vec![0; byte[0] as usize];
        s.read_exact(&mut name)?;
        let name = String::from_utf8(name)?;
        prism::validate_transfer(&name, n)?;
        fs::create_dir_all(path)?;
        let dest = path.join(&name);
        if dest.try_exists()? {
            return Err("Already received • existing file kept".into());
        }
        let id = super::connect::hex(&sha256(format!("{n}:{name}").as_bytes()));
        let part = path.join(format!(".prism-{id}.part"));
        let mut f = File::options()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .mode(0o600)
            .custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK)
            .open(&part)?;
        f.try_lock()?;
        let meta = f.metadata()?;
        if !meta.is_file()
            || meta.nlink() != 1
            || meta.uid() != unsafe { libc::geteuid() }
            || meta.mode() & 0o077 != 0
            || meta.len() > n
        {
            return Err("Unsafe partial file".into());
        }
        let mut start = meta.len();
        s.write_all(&start.to_be_bytes())?;
        copy_hash(&mut f, &mut std::io::sink(), start, &mut hash)?;
        s.read_exact(&mut digest)?;
        if hash.clone().finish() != digest {
            f.set_len(0)?;
            f.rewind()?;
            start = 0;
            hash = Sha256::new();
            s.write_all(&[0])?;
        } else {
            s.write_all(&[1])?
        }
        println!("Receiving from byte {start} of {n}");
        copy_hash(&mut s, &mut f, n - start, &mut hash)?;
        s.read_exact(&mut digest)?;
        if hash.finish() != digest {
            return Err("Checksum mismatch".into());
        }
        f.sync_all()?;
        let saved = fs::symlink_metadata(&part)?;
        if saved.ino() != meta.ino() || saved.dev() != meta.dev() {
            return Err("Partial file changed".into());
        }
        platform::publish(&part, &dest)?;
        println!("Published {name}");
        s.write_all(b"K")?;
    }
    println!("Complete • verified");
    Ok(())
}
