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
        "render" | "mini" => {
            let p = arg.parse::<u32>()?.to_string();
            run(Command::new("pdftocairo")
                .args([
                    "-png",
                    "-singlefile",
                    "-scale-to",
                    if op == "mini" { "190" } else { "1800" },
                    "-f",
                    &p,
                    "-l",
                    &p,
                    src,
                    "-",
                ])
                .stdout(writer()?))?;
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
        "office" => {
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
            let dir = tempfile::tempdir()?;
            run(Command::new("bwrap").args([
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
                "/usr/bin/libreoffice",
                "--headless",
                "--convert-to",
                "pdf",
                "--outdir",
                "/output",
                &format!("/input.{ext}"),
            ]))?;
            let pdf = dir.path().join("input.pdf");
            if !pdf.symlink_metadata()?.is_file() {
                return Err("Invalid conversion".into());
            }
            std::io::copy(&mut File::open(pdf)?, &mut writer()?)?;
        }
        "images-pdf" | "png" | "jpeg" | "rotate-image" | "thumbnail" | "list" | "flip" => {
            let mut args = a.to_vec();
            args[1] = out.into();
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
