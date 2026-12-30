mod connect;
use serde_json::Value;
use std::{
    env,
    ffi::{CString, c_char},
    fs::{self, File},
    io::Write,
    path::Path,
    process::Command,
};
type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
unsafe extern "C" {
    fn desktop(argc: i32, argv: *mut *mut c_char) -> i32;
    fn codec(argc: i32, argv: *mut *mut c_char) -> i32;
}
fn native(a: &[String], gui: bool) -> i32 {
    let bytes: Vec<_> = a
        .iter()
        .map(|s| CString::new(s.as_str()).unwrap())
        .collect();
    let mut p: Vec<_> = bytes.iter().map(|s| s.as_ptr().cast_mut()).collect();
    p.push(std::ptr::null_mut());
    unsafe {
        if gui {
            desktop(a.len() as _, p.as_mut_ptr())
        } else {
            codec(a.len() as _, p.as_mut_ptr())
        }
    }
}
fn limit() {
    unsafe {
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
fn data(op: &str, file: &str, out: &str) -> Result<()> {
    if fs::metadata(file)?.len() > 32 << 20 {
        return Err("32 MiB data limit".into());
    }
    let mut f = File::create(out)?;
    if op == "csv-json" {
        let mut r = csv::Reader::from_path(file)?;
        let h = r.headers()?.clone();
        if h.iter().collect::<std::collections::HashSet<_>>().len() != h.len() {
            return Err("Repeated column name".into());
        }
        write!(f, "[")?;
        for (i, row) in r.records().enumerate() {
            if i > 0 {
                writeln!(f, ",")?
            }
            let map: serde_json::Map<_, _> = h
                .iter()
                .zip(row?.iter())
                .map(|(k, v)| (k.into(), Value::from(v)))
                .collect();
            serde_json::to_writer(&f, &map)?;
        }
        write!(f, "]")?;
    } else {
        let json: Value = serde_json::from_reader(File::open(file)?)?;
        if op == "format-json" {
            serde_json::to_writer_pretty(&f, &json)?;
        } else {
            let rows = json.as_array().ok_or("Expected array")?;
            let keys: Vec<_> = rows
                .first()
                .and_then(Value::as_object)
                .ok_or("Expected records")?
                .keys()
                .collect();
            let mut w = csv::Writer::from_writer(f);
            w.write_record(&keys)?;
            for row in rows {
                if row
                    .as_object()
                    .is_none_or(|m| m.keys().ne(keys.iter().copied()))
                {
                    return Err("Inconsistent fields".into());
                }
                w.write_record(keys.iter().map(|k| {
                    row[*k]
                        .as_str()
                        .map(String::from)
                        .unwrap_or_else(|| row[*k].to_string())
                }))?;
            }
            w.flush()?;
        }
    }
    Ok(())
}
fn run(c: &mut Command) -> Result<()> {
    if !c.status()?.success() {
        return Err("Engine rejected input".into());
    }
    Ok(())
}
fn publish(staged: &Path, dest: &Path) -> Result<()> {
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
fn worker(a: &[String]) -> Result<()> {
    if a.len() < 3 {
        return Err("Expected operation OUTPUT INPUT [more inputs or page selection]".into());
    }
    limit();
    let op = a[0].as_str();
    unsafe {
        libc::umask(0o077);
    }
    if op == "index" {
        if native(a, false) != 0 {
            return Err("Could not update local index".into());
        }
        return Ok(());
    }
    let dest = Path::new(&a[1]);
    if dest.try_exists()? {
        return Err("Destination already exists".into());
    }
    let file = fs::canonicalize(&a[2])?;
    if !file.is_file() {
        return Err("Select a regular file".into());
    }
    let src = file.to_str().ok_or("Invalid path")?;
    let parent = dest
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or_else(|| Path::new("."));
    let staging = tempfile::Builder::new()
        .prefix("prism-stage-")
        .tempdir_in(parent)?;
    let staged = staging.path().join(if op == "extract" {
        "folder"
    } else {
        "result.pdf"
    });
    let out = staged.to_str().ok_or("Invalid destination")?;
    if op == "extract" {
        let mut args = a.to_vec();
        args[1] = out.to_owned();
        args[2] = src.to_owned();
        if native(&args, false) != 0 {
            return Err("Unsafe or invalid archive".into());
        }
        return publish(&staged, dest);
    }
    let writer = || File::create(&staged);
    let arg = a.get(3).map(String::as_str).unwrap_or("1");
    match op {
        "format-json" | "csv-json" | "json-csv" => data(op, src, out)?,
        "merge" | "pages" | "rotate" | "compress" => {
            let mut c = Command::new("qpdf");
            match op {
                "merge" => {
                    c.args(["--empty", "--pages"]);
                    for input in &a[2..] {
                        c.arg(fs::canonicalize(input)?);
                    }
                    c.arg("--");
                }
                "pages" => {
                    if !arg.chars().all(|x| x.is_ascii_digit() || ",z-".contains(x)) {
                        return Err("Invalid pages".into());
                    }
                    c.args([src, "--pages", ".", arg, "--"]);
                }
                "rotate" => {
                    c.args([src, &format!("--rotate=+90:{}", arg.parse::<u32>()?)]);
                }
                _ => {
                    c.args([
                        src,
                        "--object-streams=generate",
                        "--recompress-flate",
                        "--compression-level=9",
                    ]);
                }
            }
            run(c.arg("-").stdout(writer()?))?;
        }
        "csv-sheet" => {
            if file.metadata()?.len() > 1024 * 1024 {
                return Err("CSV exceeds 1 MiB".into());
            }
            let mut reader = csv::ReaderBuilder::new()
                .has_headers(false)
                .flexible(true)
                .from_path(src)?;
            let mut cells = serde_json::Map::new();
            for (row, record) in reader.records().enumerate() {
                let row_data = record?;
                if row >= 20 || row_data.len() > 8 {
                    return Err("Sheet limit is 8 columns by 20 rows".into());
                }
                for (col, value) in row_data.iter().enumerate() {
                    if value.contains(['\0', '\n', '\r']) || value.chars().count() > 240 {
                        return Err("Use single-line fields of at most 240 characters".into());
                    }
                    let key = format!("{}{}", (b'A' + col as u8) as char, row + 1);
                    cells.insert(key, Value::String(value.to_owned()));
                }
            }
            serde_json::to_writer(
                writer()?,
                &serde_json::json!({"prism":1,"kind":3,"layout":1,"pages":[{"body":"","notes":"","paper":0,"font":0,"layers":[],"cells":cells}]}),
            )?;
        }
        "insert" | "replace" => {
            if a.len() != 5 {
                return Err("Select base PDF, second PDF and page number".into());
            }
            let second = fs::canonicalize(&a[3])?;
            if !second.is_file() {
                return Err("Select a regular second PDF".into());
            }
            let page = a[4].parse::<u32>()?;
            let count = Command::new("qpdf").args(["--show-npages", src]).output()?;
            if !count.status.success() {
                return Err("Cannot count source pages".into());
            }
            let n = std::str::from_utf8(&count.stdout)?.trim().parse::<u32>()?;
            if page == 0 || page > n {
                return Err("Page outside source PDF".into());
            }
            let mut c = Command::new("qpdf");
            c.args([src, "--pages"]);
            if page > 1 {
                c.arg(".").arg(format!("1-{}", page - 1));
            }
            c.arg(second).arg("1-z");
            let tail = page + u32::from(op == "replace");
            if tail <= n {
                c.arg(".").arg(format!("{tail}-z"));
            }
            run(c.args(["--", "-"]).stdout(writer()?))?;
        }
        "count" => {
            let info = Command::new("qpdf").args(["--show-npages", src]).output()?;
            if !info.status.success() {
                return Err("Unable to count PDF pages".into());
            }
            fs::write(out, info.stdout)?;
        }
        "geometry" => {
            if native(&["pdf-native".into(), out.into(), src.into()], false) != 0 {
                // Poppler reports actual rotated page dimensions. Keep output locale-independent.
                let info = Command::new("pdfinfo")
                    .env("LC_ALL", "C")
                    .arg(src)
                    .output()?;
                if !info.status.success() {
                    return Err("Unable to read PDF geometry".into());
                }
                let summary = String::from_utf8_lossy(&info.stdout);
                let count: u32 = summary
                    .lines()
                    .find_map(|line| {
                        line.strip_prefix("Pages:")
                            .and_then(|n| n.trim().parse().ok())
                    })
                    .ok_or("Missing page count")?;
                if count == 0 || count > 100_000 {
                    return Err("Unsupported page count".into());
                }
                let mut output = writer()?;
                writeln!(output, "{count}")?;
                let pages = Command::new("pdfinfo")
                    .env("LC_ALL", "C")
                    .args(["-f", "1", "-l", &count.to_string(), src])
                    .output()?;
                if pages.status.success() {
                    use std::collections::BTreeMap;
                    let mut sizes = BTreeMap::<u32, (f64, f64)>::new();
                    let mut rotations = BTreeMap::<u32, i32>::new();
                    for line in String::from_utf8_lossy(&pages.stdout).lines() {
                        let mut parts = line.split_whitespace();
                        if parts.next() != Some("Page") {
                            continue;
                        }
                        let Some(page) = parts.next().and_then(|s| s.parse::<u32>().ok()) else {
                            continue;
                        };
                        if page == 0 || page > count {
                            continue;
                        }
                        match parts.next() {
                            Some("rot:") => {
                                if let Some(rot) = parts.next().and_then(|s| s.parse::<i32>().ok())
                                {
                                    rotations.insert(page, rot);
                                }
                            }
                            Some("size:") => {
                                let Some(w) = parts.next().and_then(|s| s.parse::<f64>().ok())
                                else {
                                    continue;
                                };
                                if parts.next() != Some("x") {
                                    continue;
                                }
                                let Some(h) = parts.next().and_then(|s| s.parse::<f64>().ok())
                                else {
                                    continue;
                                };
                                if w.is_finite() && h.is_finite() && w > 0.0 && h > 0.0 {
                                    sizes.insert(page, (w, h));
                                }
                            }
                            _ => {}
                        }
                    }
                    for (page, (mut w, mut h)) in sizes {
                        if rotations
                            .get(&page)
                            .is_some_and(|rot| rot.rem_euclid(180) == 90)
                        {
                            std::mem::swap(&mut w, &mut h);
                        }
                        writeln!(output, "{page} {w} {h}")?;
                    }
                }
            }
        }
        "render" | "flow-render" | "mini" | "space-mini" => {
            let p = arg.parse::<u32>()?.to_string();
            let resolution = if op == "flow-render" {
                a.get(4)
                    .and_then(|n| n.parse::<u32>().ok())
                    .unwrap_or(1200)
                    .clamp(190, 2400)
                    .to_string()
            } else if matches!(op, "mini" | "space-mini") {
                "190".into()
            } else {
                "1800".into()
            };
            let args = [
                "pdf-native".into(),
                out.into(),
                src.into(),
                p.clone(),
                resolution.clone(),
            ];
            if op == "flow-render" || native(&args, false) != 0 {
                run(Command::new("pdftocairo")
                    .args([
                        "-png",
                        "-singlefile",
                        "-scale-to",
                        &resolution,
                        "-f",
                        &p,
                        "-l",
                        &p,
                        src,
                        "-",
                    ])
                    .stdout(writer()?))?;
            }
        }
        "words" => run(Command::new("pdftotext").args(["-tsv", "-l", "500", src, out]))?,
        "text" => run(Command::new("pdftotext").args([src, out]))?,
        "ocr" => run(Command::new("tesseract")
            .args([src, "stdout"])
            .stdout(writer()?))?,
        "mp3" | "wav" => run(Command::new("ffmpeg").args([
            "-nostdin",
            "-v",
            "error",
            "-protocol_whitelist",
            "file,pipe",
            "-i",
            src,
            "-vn",
            "-f",
            op,
            "-y",
            out,
        ]))?,
        "office" | "space-office" => {
            let ext = file
                .extension()
                .and_then(|x| x.to_str())
                .unwrap_or("")
                .to_ascii_lowercase();
            if !matches!(
                ext.as_str(),
                "doc"
                    | "docx"
                    | "xls"
                    | "xlsx"
                    | "ppt"
                    | "pptx"
                    | "odt"
                    | "odp"
                    | "ods"
                    | "rtf"
                    | "txt"
            ) {
                return Err("Unsupported Office type".into());
            }
            if file.metadata()?.len() == 0 {
                return Err("The selected Office file is empty.".into());
            }
            // Never fall back to unsandboxed Office execution.
            let engine = ["/usr/bin/libreoffice", "/usr/bin/soffice"]
                .into_iter()
                .find(|p| Path::new(p).is_file())
                .ok_or("Office engine missing. Install libreoffice-writer, libreoffice-calc and libreoffice-impress using your package manager, then reopen the file.")?;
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
                    dir.path().to_str().unwrap(),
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
            let pdf = dir.path().join("input.pdf");
            if !pdf
                .symlink_metadata()
                .is_ok_and(|m| m.is_file() && m.len() > 5)
            {
                return Err("Office produced no PDF. Check the format, password protection and installed import filters.".into());
            }
            let mut header = [0; 5];
            std::io::Read::read_exact(&mut File::open(&pdf)?, &mut header)?;
            if &header != b"%PDF-" {
                return Err("Office returned an invalid PDF.".into());
            }
            if op == "space-office" {
                // Preview only, using the very same isolated Office conversion path.
                run(Command::new("pdftocairo")
                    .args([
                        "-png",
                        "-singlefile",
                        "-scale-to",
                        "320",
                        "-f",
                        "1",
                        "-l",
                        "1",
                    ])
                    .arg(&pdf)
                    .arg("-")
                    .stdout(writer()?))?;
            } else {
                std::io::copy(&mut File::open(pdf)?, &mut writer()?)?;
            }
        }
        "images-pdf" | "png" | "jpeg" | "rotate-image" | "thumbnail" | "space-thumb" | "list"
        | "flip" => {
            let mut args = a.to_vec();
            args[1] = out.into();
            if op == "space-thumb" {
                args[0] = "thumbnail".into();
            }
            if native(&args, false) != 0 {
                return Err("Invalid or unsupported input".into());
            }
        }
        _ => return Err("Unknown operation".into()),
    }
    if fs::symlink_metadata(out)?.len() == 0 && !matches!(op, "text" | "ocr" | "list") {
        return Err("Empty engine output".into());
    }
    File::open(out)?.sync_all()?;
    publish(&staged, dest)?;
    Ok(())
}
fn main() {
    let a: Vec<_> = env::args().collect();
    match a.get(1).map(String::as_str) {
        Some("connect") if a.len() >= 5 && (a[2] != "host" || a.len() >= 6) => {
            if let Err(e) = connect::start(&a[2..]) {
                println!("Stopped • {e}");
                std::process::exit(1)
            }
        }
        Some("--pdf-worker") if a.len() == 3 => {
            limit();
            std::process::exit(native(&a[1..], false))
        }
        Some("--version") => println!("PRISM 0.1.0"),
        Some("--help") => println!(
            "prism [--new-window] [FILE...] | --workspace NAME | convert OP OUTPUT INPUT...\nmerge pages insert replace rotate compress render text office images-pdf png jpeg rotate-image flip thumbnail list extract csv-sheet csv-json json-csv format-json ocr mp3 wav"
        ),
        Some("convert") => {
            if let Err(e) = worker(&a[2..]) {
                eprintln!("{e}");
                std::process::exit(1)
            }
        }
        _ => std::process::exit(native(&a, true)),
    }
}
