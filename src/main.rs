mod bundle;
mod connect;
mod ocr;
mod pdf_crop;
mod pdf_tools;
#[cfg(target_os = "linux")]
#[path = "platform/linux.rs"]
mod platform;
mod resume;
mod space_bundle;
use platform::{limit, publish};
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
            let Ok(path) = env::current_exe() else {
                return 1;
            };
            let Ok(path) = CString::new(path.as_os_str().as_encoded_bytes()) else {
                return 1;
            };
            p[0] = path.as_ptr().cast_mut();
            desktop(a.len() as _, p.as_mut_ptr())
        } else {
            codec(a.len() as _, p.as_mut_ptr())
        }
    }
}
fn run(c: &mut Command) -> Result<()> {
    if !c.status()?.success() {
        return Err("Engine rejected input".into());
    }
    Ok(())
}
fn worker(a: &[String]) -> Result<()> {
    if a.len() < 3 {
        return Err("Expected operation OUTPUT INPUT [more inputs or page selection]".into());
    }
    limit();
    let op = a[0].as_str();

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
    let parent = dest
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or_else(|| Path::new("."));
    let staging = tempfile::Builder::new()
        .prefix("prism-stage-")
        .tempdir_in(parent)?;
    let staged = staging.path().join(if matches!(op, "extract" | "split") {
        "folder"
    } else {
        "result.pdf"
    });
    if op == "pdf-create" {
        pdf_tools::create_pdf(
            &staged,
            a.get(2).map(String::as_str).unwrap_or("1|A4"),
            a.get(3).map(String::as_str).unwrap_or(""),
        )?;
        return publish(&staged, dest);
    }
    let file = fs::canonicalize(&a[2])?;
    if !file.is_file() && !(op == "bundle" && file.is_dir()) {
        return Err("Select a regular file".into());
    }
    let src = file.to_str().ok_or("Invalid path")?;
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
    if op == "split" {
        let chunk = a
            .get(3)
            .and_then(|v| v.parse::<u32>().ok())
            .unwrap_or(1)
            .clamp(1, 1000);
        fs::create_dir(&staged)?;
        let pattern = staged.join("page-%d.pdf");
        run(Command::new("qpdf")
            .arg(format!("--split-pages={chunk}"))
            .arg(src)
            .arg(pattern.to_str().ok_or("Invalid staging path")?))?;
        let mut pages = 0usize;
        for entry in fs::read_dir(&staged)? {
            let entry = entry?;
            if entry.file_type()?.is_file() {
                File::open(entry.path())?.sync_all()?;
                pages += 1;
            }
        }
        if pages == 0 {
            return Err("Split produced no PDF pages".into());
        }
        return publish(&staged, dest);
    }
    let writer = || File::create(&staged);
    let arg = a.get(3).map(String::as_str).unwrap_or("1");
    match op {
        "images-pdf"
            if a[2..].iter().all(|input| {
                Path::new(input)
                    .extension()
                    .and_then(|ext| ext.to_str())
                    .is_some_and(|ext| {
                        matches!(ext.to_ascii_lowercase().as_str(), "png" | "jpg" | "jpeg")
                    })
            }) =>
        {
            prism::convert::staged(op, &a[2..], &staged)?
        }
        "format-json" | "csv-json" | "json-csv" | "office-import" | "office-export"
        | "office-archive" | "office-original" | "odf-export" | "csv-sheet" => {
            prism::convert::staged(op, &[&file], &staged)?
        }
        "space-pack" => space_bundle::pack(&file, &staged)?,
        "space-unpack" => space_bundle::unpack(&file, &staged, dest)?,
        "bundle" => bundle::pack(&a[2..], &staged)?,
        "space-video" => {
            run(Command::new("ffmpeg").args([
                "-nostdin",
                "-v",
                "error",
                "-i",
                src,
                "-frames:v",
                "1",
                "-vf",
                "scale=320:-2:force_original_aspect_ratio=decrease",
                "-f",
                "image2",
                "-c:v",
                "png",
                "-y",
                out,
            ]))?;
        }
        "redact-preview" => {
            let page = arg.parse::<u32>()?.to_string();
            if native(
                &[
                    "pdf-native".into(),
                    out.into(),
                    src.into(),
                    page,
                    "1600".into(),
                ],
                false,
            ) != 0
            {
                return Err("Cannot render the redaction preview".into());
            }
        }
        "redact-pixels" => {
            let regions = a.get(4).ok_or("Select at least one region")?;
            if native(
                &[
                    op.into(),
                    out.into(),
                    src.into(),
                    arg.into(),
                    regions.clone(),
                ],
                false,
            ) != 0
            {
                return Err("Redaction failed or page changed. Reopen the preview.".into());
            }
        }
        "pdf-sign" => pdf_tools::sign(
            src,
            &staged,
            a.get(3).ok_or("Choose a signing certificate")?,
        )?,
        "pdf-verify" | "pdf-certificates" => {
            pdf_tools::report(src, &staged, op == "pdf-certificates")?
        }
        "annotated-pdf" => {
            let original = a.get(3).map_or(a[2].as_str(), String::as_str);
            if native(&[op.into(), out.into(), src.into(), original.into()], false) != 0 {
                return Err("Could not render annotated PDF".into());
            }
        }
        "pdf-links" => pdf_crop::page_links(src, &staged, arg, None)?,
        "pdf-link-edit" => {
            pdf_crop::page_links(src, &staged, arg, Some(a.get(4).ok_or("Missing target")?))?
        }
        "pdf-link" => pdf_crop::link(src, &staged, arg, a.get(4).ok_or("Missing target")?)?,
        "pdf-forms" => pdf_tools::list_forms(src, &staged)?,
        "pdf-fill" => return Err("Form filling is disabled in this release".into()),
        "pdf-info" => pdf_tools::read_metadata(src, &staged)?,
        "pdf-resize" | "pdf-canvas" => {
            pdf_tools::resize_pages(src, &staged, arg, op == "pdf-resize")?
        }
        "pdf-bookmarks-get" => pdf_tools::read_bookmarks(src, &staged)?,
        "pdf-bookmarks-set" => pdf_tools::write_bookmarks(src, &staged, arg)?,
        "pdf-insert" => pdf_tools::insert_pages(
            src,
            &staged,
            arg,
            a.get(4).map(String::as_str).unwrap_or("end"),
        )?,
        "engine-diagnostics" => {
            let has = |cmd: &str| {
                Command::new("which")
                    .arg(cmd)
                    .output()
                    .map(|o| o.status.success())
                    .unwrap_or(false)
            };
            let office_ok = platform::prism_office_available() != 0;
            let report = format!(
                "PRISM Engine Diagnostics\n\
                 Platform: {} ({})\n\
                 Native Office engines: DOCX, PPTX (col/bar/line/pie charts, tables, equations), XLSX (typed sparse + formulas), ODT, ODP, ODS\n\
                 Native PDF overlays: text, image/signature, watermark, page numbers, background colour\n\
                 qpdf (forms, links, split, merge, crop, AES-256): {}\n\
                 pdftotext: {}\n\
                 pdfsig (CAdES certificate store): {}\n\
                 ffmpeg (video thumbnails): {}\n\
                 Sandboxed LibreOffice fallback: {}\n",
                std::env::consts::OS,
                std::env::consts::ARCH,
                if has("qpdf") { "available" } else { "missing" },
                if has("pdftotext") {
                    "available"
                } else {
                    "missing"
                },
                if has("pdfsig") {
                    "available"
                } else {
                    "missing"
                },
                if has("ffmpeg") {
                    "available"
                } else {
                    "missing"
                },
                if office_ok {
                    "available"
                } else {
                    "unavailable"
                },
            );
            fs::write(&staged, report)?;
        }
        "crop" => pdf_crop::export(src, &staged, arg)?,
        "stamp-text" => {
            let av = |i: usize| a.get(i).map(String::as_str).ok_or("Missing argument");
            pdf_tools::stamp_text(
                src,
                &staged,
                av(3)?,
                av(4)?,
                av(5)?,
                av(6)?,
                av(7)?,
                av(8)?,
                av(9)?,
                av(10)?,
            )?
        }
        "stamp-image" => {
            let av = |i: usize| a.get(i).map(String::as_str).ok_or("Missing argument");
            pdf_tools::stamp_image(
                src,
                &staged,
                av(3)?,
                av(4)?,
                av(5)?,
                av(6)?,
                av(7)?,
                av(8)?,
                av(9)?,
            )?
        }
        "background" => pdf_tools::background(src, &staged, arg, a.get(4).map(String::as_str))?,
        "watermark" => pdf_tools::watermark(src, &staged, arg, a.get(4).map(String::as_str))?,
        "page-numbers" => pdf_tools::page_numbers(
            src,
            &staged,
            a.get(3).map(String::as_str).unwrap_or("bottom-center:1:"),
        )?,
        "metadata" => pdf_tools::set_metadata(src, &staged, arg)?,
        "encrypt" => pdf_tools::encrypt(src, &staged, arg)?,
        "decrypt" => pdf_tools::unlock(src, &staged, arg)?,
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
        "slide-preview" => {
            unsafe extern "C" {
                fn prism_slide_pdf(input: *const c_char, output: *const c_char) -> i32;
            }
            let manifest = staging.path().join("slides.prism");
            prism::office::import(&file, &manifest)?;
            let input = CString::new(manifest.as_os_str().as_encoded_bytes())?;
            let output = CString::new(out)?;
            // Both paths live in this worker's private staging directory.
            if unsafe { prism_slide_pdf(input.as_ptr(), output.as_ptr()) } == 0 {
                return Err("Native slide preview could not render this deck".into());
            }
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
                    .clamp(190, 4096)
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
        "words" => {
            let first = arg.parse::<u32>()?;
            let last = a.get(4).map_or(Ok(100_000), |s| s.parse::<u32>())?;
            if first == 0 || first > last || last > 100_000 {
                return Err("Invalid text page range".into());
            }
            if native(
                &[
                    "pdf-words".into(),
                    out.into(),
                    src.into(),
                    first.to_string(),
                    last.to_string(),
                ],
                false,
            ) != 0
            {
                run(Command::new("pdftotext").args([
                    "-tsv",
                    "-f",
                    arg,
                    "-l",
                    &last.to_string(),
                    src,
                    out,
                ]))?;
            }
        }
        "text" => run(Command::new("pdftotext").args([src, out]))?,
        "ocr" | "searchable-pdf" => ocr::recognize(
            &file,
            &staged,
            op == "searchable-pdf",
            a.get(3).map_or("eng", String::as_str),
        )?,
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
            let dir = platform::office(src, &ext)?;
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
                let page = arg.parse::<u32>()?.clamp(1, 1_000_000).to_string();
                run(Command::new("pdftocairo")
                    .args([
                        "-png",
                        "-singlefile",
                        "-scale-to",
                        "320",
                        "-f",
                        &page,
                        "-l",
                        &page,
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
        Some("--version") => println!("PRISM {}", env!("CARGO_PKG_VERSION")),
        Some("--help") => println!(
            "prism [--new-window] [FILE...] | --workspace NAME | convert OP OUTPUT INPUT...\noffice-import office-archive office-original office-export odf-export slide-preview merge pages insert replace rotate crop compress render text office images-pdf png jpeg rotate-image flip thumbnail list extract csv-sheet csv-json json-csv format-json ocr searchable-pdf pdf-create mp3 wav"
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
