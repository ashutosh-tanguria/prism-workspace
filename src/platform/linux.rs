//! Linux host policy. Never launch Office outside the private namespace.
use super::*;
use std::{net::TcpStream, os::unix::fs::OpenOptionsExt};

pub fn deadline(seconds: u32) {
    unsafe {
        libc::alarm(seconds);
    }
}

pub fn open_source(path: &Path) -> Result<File> {
    Ok(File::options()
        .read(true)
        .custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK)
        .open(path)?)
}
pub fn limit() {
    unsafe {
        libc::umask(0o077);
        for (kind, n) in [
            (libc::RLIMIT_AS, 1536 << 20),
            (libc::RLIMIT_FSIZE, 512 << 20),
            (libc::RLIMIT_CPU, 60),
        ] {
            let l = libc::rlimit {
                rlim_cur: n,
                rlim_max: n,
            };
            if libc::setrlimit(kind, &l) != 0 {
                std::process::exit(2)
            }
        }
        libc::alarm(120);
    }
}
pub fn publish(staged: &Path, dest: &Path) -> Result<()> {
    let from = CString::new(staged.as_os_str().as_encoded_bytes())?;
    let to = CString::new(dest.as_os_str().as_encoded_bytes())?;
    // The staging directory and final name live on the same mount.
    if unsafe {
        libc::renameat2(
            libc::AT_FDCWD,
            from.as_ptr(),
            libc::AT_FDCWD,
            to.as_ptr(),
            libc::RENAME_NOREPLACE,
        )
    } != 0
    {
        return Err(std::io::Error::last_os_error().into());
    }
    Ok(())
}
// Only probe trusted system locations visible inside the /usr-only namespace.
fn office_engine() -> Option<&'static str> {
    ["/usr/bin/libreoffice", "/usr/bin/soffice"]
        .into_iter()
        .find(|p| Path::new(p).is_file())
}

#[unsafe(no_mangle)]
pub extern "C" fn prism_office_available() -> i32 {
    (office_engine().is_some()
        && Path::new("/usr/bin/bwrap").is_file()
        && Path::new("/usr/bin/timeout").is_file()) as i32
}

pub fn office(src: &str, ext: &str) -> Result<tempfile::TempDir> {
    // Never fall back to unsandboxed Office execution.
    let engine = office_engine().ok_or("Office engine missing. Install libreoffice-writer, libreoffice-calc and libreoffice-impress using your package manager, then reopen the file.")?;
    if !Path::new("/usr/bin/bwrap").is_file() {
        return Err("Office sandbox missing. Install bubblewrap, then retry.".into());
    }
    let dir = tempfile::tempdir()?;
    // Keep the worker process group intact for tab-close cancellation.
    let status = Command::new("/usr/bin/timeout")
        .args([
            "--foreground",
            "--kill-after=5s",
            "90s",
            "/usr/bin/bwrap",
            "--unshare-all",
            "--die-with-parent",
            "--clearenv",
            "--ro-bind",
            "/usr",
            "/usr",
            "--symlink",
            "usr/lib",
            "/lib",
            "--symlink",
            "usr/lib64",
            "/lib64",
            "--symlink",
            "usr/bin",
            "/bin",
            "--ro-bind",
            "/etc/fonts",
            "/etc/fonts",
            // Debian packages symlink main.xcd here from /usr.
            "--ro-bind-try",
            "/etc/libreoffice/registry",
            "/etc/libreoffice/registry",
            "--dev",
            "/dev",
            "--proc",
            "/proc",
            "--tmpfs",
            "/tmp",
            "--setenv",
            "HOME",
            "/tmp",
            "--setenv",
            "PATH",
            "/usr/bin",
            "--bind",
            dir.path().to_str().ok_or("Invalid temporary path")?,
            "/output",
            "--ro-bind",
            src,
            &format!("/input.{ext}"),
            engine,
            "-env:UserInstallation=file:///tmp/prism-profile",
            "--headless",
            "--convert-to",
            "pdf",
            "--outdir",
            "/output",
            &format!("/input.{ext}"),
        ])
        .stdout(std::process::Stdio::null())
        .stderr(std::process::Stdio::null())
        .status()
        .map_err(|_| "Could not start the Office timeout supervisor (coreutils).")?;
    match status.code() {
                Some(0) => (),
                Some(124 | 137) => return Err("Office conversion exceeded the 90 second limit.".into()),
                Some(125..=127) => return Err("Could not launch the Office sandbox. Check Bubblewrap permissions.".into()),
                _ => return Err("Office sandbox or engine failed. Check namespace permissions and LibreOffice configuration.".into()),
            }
    Ok(dir)
}
// An approval belongs to exactly one live peer. Observe TCP close even when
// the user has not answered the host prompt. The session alarm still applies.
pub fn wait_for_input(stream: &TcpStream) -> Result<()> {
    use std::os::fd::AsRawFd;
    let mut watched = [
        libc::pollfd {
            fd: libc::STDIN_FILENO,
            events: libc::POLLIN,
            revents: 0,
        },
        libc::pollfd {
            fd: stream.as_raw_fd(),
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
    if watched[0].revents & libc::POLLIN == 0 {
        return Err("Declined".into());
    }
    Ok(())
}
