//! Desktop PDF Studio Pro operations backed by qpdf and pure overlays.
//! Passwords are passed through private staging job JSON files, never
//! exposed in process command-line arguments.
use super::{fs, run, Command, File, Path, Result};
use serde_json::{json, Value};
use std::io::Write;
#[cfg(unix)]
use std::os::unix::fs::OpenOptionsExt;

fn write_private(path: &Path, data: &[u8]) -> Result<()> {
    let mut opts = fs::OpenOptions::new();
    opts.write(true).create_new(true);
    #[cfg(unix)]
    opts.mode(0o600);
    let mut file = opts.open(path)?;
    file.write_all(data)?;
    file.sync_all()?;
    Ok(())
}

fn page_sizes(source: &Path) -> Result<Vec<(f64, f64)>> {
    let meta = source.with_extension("sizes.json");
    run(Command::new("qpdf")
        .args([
            "--json=2",
            "--json-key=qpdf",
            "--json-key=pages",
            "--json-stream-data=none",
        ])
        .arg(source)
        .stdout(File::create(&meta)?))?;
    if fs::metadata(&meta)?.len() > 32 << 20 {
        return Err("PDF metadata exceeds 32 MiB".into());
    }
    let doc: Value = serde_json::from_slice(&fs::read(meta)?)?;
    let pages = doc["pages"].as_array().ok_or("Missing PDF page tree")?;
    let objects = &doc["qpdf"][1];
    if !objects["trailer"]["value"]["/Encrypt"].is_null() {
        return Err("Encrypted documents require an unlocked copy first".into());
    }
    let mut out = Vec::with_capacity(pages.len());
    for page in pages {
        let key = page["object"].as_str().ok_or("Missing page ref")?;
        let dict = objects
            .get(format!("obj:{key}"))
            .and_then(|v| v.get("value"))
            .ok_or("Missing page object")?;
        let mut cur = dict;
        let mut box_val = None;
        for _ in 0..64 {
            if let Some(v) = cur.get("/MediaBox").filter(|v| !v.is_null()) {
                box_val = Some(v);
                break;
            }
            let Some(parent) = cur.get("/Parent").and_then(Value::as_str) else {
                break;
            };
            cur = objects
                .get(format!("obj:{parent}"))
                .and_then(|v| v.get("value"))
                .ok_or("Missing parent page object")?;
        }
        let arr = box_val
            .and_then(Value::as_array)
            .filter(|a| a.len() == 4)
            .ok_or("Missing MediaBox")?;
        let x0 = arr[0].as_f64().unwrap_or(0.0);
        let y0 = arr[1].as_f64().unwrap_or(0.0);
        let x1 = arr[2].as_f64().unwrap_or(612.0);
        let y1 = arr[3].as_f64().unwrap_or(792.0);
        out.push(((x1 - x0).abs().max(10.0), (y1 - y0).abs().max(10.0)));
    }
    Ok(out)
}

/// Apply a transparent diagonal watermark PDF across every page.
pub fn watermark(src: &str, staged: &Path, text: &str, opacity_pct: Option<&str>) -> Result<()> {
    let source = staged.with_extension("wm-src.pdf");
    if fs::metadata(src)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    fs::copy(src, &source)?;
    let sizes = page_sizes(&source)?;
    let (w, h) = sizes.first().copied().unwrap_or((612.0, 792.0));
    let opacity = opacity_pct
        .and_then(|s| s.parse::<f64>().ok())
        .map(|p| (p / 100.0).clamp(0.05, 1.0))
        .unwrap_or(0.18);
    let overlay_bytes =
        prism::pdf_overlay::watermark_pdf(text, w, h, opacity, 42.0, [0.35, 0.35, 0.42])?;
    let overlay = staged.with_extension("wm-overlay.pdf");
    write_private(&overlay, &overlay_bytes)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg("--overlay")
        .arg(&overlay)
        .args(["--repeat=1", "--"])
        .arg(staged))
}

/// Apply sequential page numbers to every page of the PDF.
/// `spec`: optional `"position:start:prefix"` (e.g. `"bottom-center:1:Page "`).
pub fn page_numbers(src: &str, staged: &Path, spec: &str) -> Result<()> {
    let source = staged.with_extension("pn-src.pdf");
    if fs::metadata(src)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    fs::copy(src, &source)?;
    let sizes = page_sizes(&source)?;
    let mut parts = spec.splitn(3, ':');
    let position = parts
        .next()
        .filter(|s| !s.is_empty())
        .unwrap_or("bottom-center");
    let start = parts
        .next()
        .and_then(|s| s.parse::<u32>().ok())
        .unwrap_or(1)
        .max(1);
    let prefix = parts.next().unwrap_or("");
    let overlay_bytes =
        prism::pdf_overlay::page_numbers_pdf(&sizes, start, position, prefix, true)?;
    let overlay = staged.with_extension("pn-overlay.pdf");
    write_private(&overlay, &overlay_bytes)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg("--overlay")
        .arg(&overlay)
        .arg("--")
        .arg(staged))
}

/// Update PDF `/Info` metadata from a JSON object (keys: Title, Author, Subject, Keywords).
pub fn set_metadata(src: &str, staged: &Path, json_path: &str) -> Result<()> {
    if fs::metadata(src)?.len() > 512 << 20 || fs::metadata(json_path)?.len() > 64 * 1024 {
        return Err("Input exceeds limits".into());
    }
    let fields: Value = serde_json::from_slice(&fs::read(json_path)?)?;
    let map = fields.as_object().ok_or("Expected metadata JSON object")?;
    let source = staged.with_extension("meta-src.pdf");
    fs::copy(src, &source)?;
    let meta = staged.with_extension("meta-in.json");
    run(Command::new("qpdf")
        .args(["--json=2", "--json-key=qpdf", "--json-stream-data=none"])
        .arg(&source)
        .stdout(File::create(&meta)?))?;
    let mut doc: Value = serde_json::from_slice(&fs::read(&meta)?)?;
    let info_ref = doc["qpdf"][1]["trailer"]["value"]["/Info"]
        .as_str()
        .map(str::to_owned);
    let mut target_info = if let Some(ref key) = info_ref {
        doc["qpdf"][1]
            .get(format!("obj:{key}"))
            .cloned()
            .unwrap_or_else(|| json!({"value": {}}))
    } else {
        json!({"value": {}})
    };
    let obj = target_info["value"]
        .as_object_mut()
        .ok_or("Invalid /Info object")?;
    for key in ["Title", "Author", "Subject", "Keywords", "Creator"] {
        if let Some(val) = map.get(key).and_then(Value::as_str) {
            if val.len() > 512 || val.chars().any(char::is_control) {
                return Err("Invalid metadata field".into());
            }
            obj.insert(format!("/{key}"), json!(format!("u:{val}")));
        }
    }
    let mut patch = json!({});
    if let Some(key) = info_ref {
        patch[format!("obj:{key}")] = target_info;
    } else {
        let next = doc["qpdf"][0]["maxobjectid"]
            .as_u64()
            .filter(|n| *n < i32::MAX as u64)
            .ok_or("Invalid PDF object count")?
            + 1;
        doc["qpdf"][0]["maxobjectid"] = json!(next);
        patch[format!("obj:{next} 0 R")] = target_info;
        let mut trailer = doc["qpdf"][1]["trailer"].clone();
        trailer["value"]["/Info"] = json!(format!("{next} 0 R"));
        patch["trailer"] = trailer;
    }
    doc["qpdf"][1] = patch;
    let update = staged.with_extension("meta-patch.json");
    serde_json::to_writer(File::create(&update)?, &doc)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg(format!("--update-from-json={}", update.display()))
        .arg(staged))
}

/// Password-protect a PDF with AES-256 without leaking passwords via argv.
/// `secret_file` must be a regular file containing `user_password` (and optional newline + `owner_password`).
pub fn encrypt(src: &str, staged: &Path, secret_file: &str) -> Result<()> {
    if fs::metadata(src)?.len() > 512 << 20 || fs::metadata(secret_file)?.len() > 4096 {
        return Err("Input exceeds limits".into());
    }
    let raw = fs::read_to_string(secret_file)?;
    let mut lines = raw.lines();
    let user = lines.next().unwrap_or("");
    let owner = lines.next().filter(|s| !s.is_empty()).unwrap_or(user);
    if user.is_empty()
        || lines.next().is_some()
        || [user, owner]
            .iter()
            .any(|p| p.len() > 127 || p.chars().any(char::is_control))
    {
        return Err("Provide a password of 1–127 bytes without control characters".into());
    }
    protected_job(
        src,
        staged,
        json!({"encrypt": {
            "userPassword": user, "ownerPassword": owner, "256bit": {}
        }}),
    )
}

fn protected_job(src: &str, staged: &Path, options: Value) -> Result<()> {
    let path = staged.with_extension("private.json");
    write_private(&path, &serde_json::to_vec(&options)?)?;
    let result = run(Command::new("qpdf")
        .arg(src)
        .arg(format!("--job-json-file={}", path.display()))
        .arg(staged));
    let _ = fs::remove_file(path);
    result
}

pub fn unlock(src: &str, staged: &Path, secret_file: &str) -> Result<()> {
    if fs::metadata(src)?.len() > 512 << 20 || fs::metadata(secret_file)?.len() > 4096 {
        return Err("Input exceeds limits".into());
    }
    let password = fs::read_to_string(secret_file)?;
    protected_job(
        src,
        staged,
        json!({"password": password.trim_end_matches(['\r','\n']), "decrypt": ""}),
    )
}

/// Delegate to Poppler's configured certificate store. Never request a PIN on argv.
pub fn sign(src: &str, staged: &Path, nickname: &str) -> Result<()> {
    if nickname.is_empty() || nickname.len() > 512 || nickname.chars().any(char::is_control) {
        return Err("Enter a certificate nickname".into());
    }
    run(Command::new("pdfsig")
        .args([
            "-add-signature",
            "-etsi",
            "-digest",
            "SHA256",
            "-nick",
            nickname,
            src,
        ])
        .arg(staged)
        .stdin(std::process::Stdio::null()))?;
    if fs::metadata(staged)?.len() == 0 {
        return Err("Signing did not produce a document".into());
    }
    Ok(())
}

pub fn report(src: &str, staged: &Path, list: bool) -> Result<()> {
    let mut command = Command::new("pdfsig");
    if list {
        command.arg("-list-nicks");
    } else {
        command.args(["-no-ocsp", src]);
    }
    let status = command
        .stdin(std::process::Stdio::null())
        .stdout(File::create(staged)?)
        .status()?;
    let size = fs::metadata(staged)?.len();
    if size == 0 || size > 1 << 20 {
        return Err("Certificate report unavailable or too large".into());
    }
    if !status.success() {
        writeln!(
            fs::OpenOptions::new().append(true).open(staged)?,
            "\nPoppler exited with {status}. Do not assume a valid signature."
        )?;
    }
    Ok(())
}
