//! Desktop PDF Studio Pro operations backed by qpdf and pure overlays.
//! Passwords are passed through private staging job JSON files, never
//! exposed in process command-line arguments.
use super::{Command, File, Path, Result, fs, run};
use serde_json::{Value, json};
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

pub(super) fn page_sizes(source: &Path) -> Result<Vec<(f64, f64)>> {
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
/// Apply a solid colour background under every page, preserving page sizes.
pub fn background(src: &str, staged: &Path, color: &str, opacity_pct: Option<&str>) -> Result<()> {
    let source = staged.with_extension("bg-src.pdf");
    if fs::metadata(src)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    fs::copy(src, &source)?;
    let sizes = page_sizes(&source)?;
    let rgb = color_rgb(color)?;
    let opacity = opacity_pct
        .and_then(|s| s.parse::<f64>().ok())
        .map(|p| (p / 100.0).clamp(0.05, 1.0))
        .unwrap_or(1.0);
    let overlay_bytes = prism::pdf_overlay::background_pdf(&sizes, rgb, opacity)?;
    let overlay = staged.with_extension("bg-overlay.pdf");
    write_private(&overlay, &overlay_bytes)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg("--underlay")
        .arg(&overlay)
        .arg("--")
        .arg(staged))
}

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

fn stamp_page(
    src: &str,
    staged: &Path,
    page: &str,
) -> Result<(std::path::PathBuf, usize, f64, f64)> {
    if fs::metadata(src)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    let source = staged.with_extension("stamp-src.pdf");
    fs::copy(src, &source)?;
    let sizes = page_sizes(&source)?;
    let number = page.trim().parse::<usize>()?;
    let (w, h) = sizes
        .get(number.checked_sub(1).ok_or("Page number starts at 1")?)
        .copied()
        .ok_or("Page outside document")?;
    Ok((source, number, w, h))
}

fn apply_overlay(source: &Path, staged: &Path, overlay_bytes: &[u8], page: usize) -> Result<()> {
    let overlay = staged.with_extension("stamp-overlay.pdf");
    write_private(&overlay, overlay_bytes)?;
    run(Command::new("qpdf")
        .arg(source)
        .arg("--overlay")
        .arg(&overlay)
        .arg(format!("--to={page}"))
        .arg("--")
        .arg(staged))
}

fn color_rgb(value: &str) -> Result<[f64; 3]> {
    let hex = value
        .trim()
        .strip_prefix('#')
        .ok_or("Use a #RRGGBB colour")?;
    if hex.len() != 6 || !hex.chars().all(|c| c.is_ascii_hexdigit()) {
        return Err("Use a #RRGGBB colour".into());
    }
    let channel = |i: usize| -> Result<f64> {
        u8::from_str_radix(&hex[i..i + 2], 16)
            .map(|v| f64::from(v) / 255.0)
            .map_err(|_| "Invalid colour".into())
    };
    Ok([channel(0)?, channel(2)?, channel(4)?])
}

/// Place editable text or a visual signature on one PDF page.
pub fn stamp_text(
    src: &str,
    staged: &Path,
    page: &str,
    x: &str,
    y: &str,
    size: &str,
    color: &str,
    opacity: &str,
    italic: &str,
    text: &str,
) -> Result<()> {
    let (source, number, w, h) = stamp_page(src, staged, page)?;
    let x: f64 = x.trim().parse()?;
    let y: f64 = y.trim().parse()?;
    let size: f64 = size.trim().parse()?;
    let alpha: f64 = opacity
        .trim()
        .parse::<f64>()
        .map(|p| (p / 100.0).clamp(0.05, 1.0))
        .unwrap_or(0.9);
    let rgb = color_rgb(color)?;
    let overlay = prism::pdf_overlay::text_overlay_pdf(
        text,
        w,
        h,
        x,
        y,
        size,
        rgb,
        alpha,
        italic == "1",
        0.0,
    )?;
    apply_overlay(&source, staged, &overlay, number)
}

/// Place a PNG or JPEG image (for example a drawn visual signature) on one PDF page.
pub fn stamp_image(
    src: &str,
    staged: &Path,
    page: &str,
    x: &str,
    y: &str,
    width: &str,
    height: &str,
    opacity: &str,
    image: &str,
) -> Result<()> {
    let (source, number, pw, ph) = stamp_page(src, staged, page)?;
    let x: f64 = x.trim().parse()?;
    let y: f64 = y.trim().parse()?;
    let w: f64 = width.trim().parse()?;
    let h: f64 = height.trim().parse()?;
    let alpha: f64 = opacity
        .trim()
        .parse::<f64>()
        .map(|p| (p / 100.0).clamp(0.05, 1.0))
        .unwrap_or(1.0);
    if image.trim().is_empty() {
        return Err("Choose an image or signature file".into());
    }
    let overlay =
        prism::pdf_overlay::image_overlay_pdf(Path::new(image.trim()), pw, ph, x, y, w, h, alpha)?;
    apply_overlay(&source, staged, &overlay, number)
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

fn qpdf_resolve<'a>(objects: &'a Value, v: &'a Value) -> Option<&'a Value> {
    match v.as_str() {
        Some(r) if r.ends_with(" R") => {
            objects.get(format!("obj:{r}")).and_then(|o| o.get("value"))
        }
        _ => Some(v),
    }
}

fn qpdf_str(v: &Value) -> String {
    match v.as_str() {
        Some(s) => s
            .strip_prefix("u:")
            .or_else(|| s.strip_prefix("b:"))
            .unwrap_or(s)
            .to_owned(),
        None => String::new(),
    }
}

#[derive(Clone, Copy, Default)]
struct Attributes<'a> {
    ft: Option<&'a str>,
    flags: u64,
    limit: Option<u64>,
    value: Option<&'a Value>,
    options: Option<&'a Value>,
}

#[derive(Default)]
struct Form {
    seen: std::collections::HashSet<String>,
    fields: Vec<Value>,
}

impl Form {
    fn visit<'a>(
        &mut self,
        objects: &'a Value,
        node: &str,
        prefix: &str,
        depth: usize,
        mut attrs: Attributes<'a>,
    ) -> Result<()> {
        if depth > 24 || self.seen.len() >= 4096 || !self.seen.insert(node.to_owned()) {
            return Err("Excessive or cyclic PDF form tree".into());
        }
        let dict = &objects[format!("obj:{node}")]["value"];
        if !dict.is_object() || !node.ends_with(" R") {
            return Err("Invalid field reference".into());
        }
        let get = |key: &str| dict.get(key).and_then(|v| qpdf_resolve(objects, v));
        let part = get("/T").map(qpdf_str).unwrap_or_default();
        let name = match (prefix.is_empty(), part.is_empty()) {
            (true, true) => node.to_owned(),
            (true, false) => part,
            (_, true) => prefix.to_owned(),
            _ => format!("{prefix}.{part}"),
        };
        if name.len() > 4096 {
            return Err("Form field name too long".into());
        }
        attrs.ft = get("/FT").and_then(Value::as_str).or(attrs.ft);
        if dict.get("/Ff").is_some() {
            attrs.flags = get("/Ff")
                .and_then(Value::as_u64)
                .ok_or("Invalid field flags")?;
        }
        attrs.limit = get("/MaxLen").and_then(Value::as_u64).or(attrs.limit);
        attrs.value = get("/V").or(attrs.value);
        attrs.options = get("/Opt").or(attrs.options);
        let kids = get("/Kids")
            .map(|v| v.as_array().ok_or("Malformed field children"))
            .transpose()?;
        let mut widgets = Vec::new();
        if let Some(children) = kids {
            if children.len() > 4096 {
                return Err("Too many form children".into());
            }
            let mut nested = false;
            for child in children {
                let id = child.as_str().ok_or("Unsupported direct field")?;
                let widget = qpdf_resolve(objects, child).ok_or("Missing field child")?;
                if widget["/Subtype"] == "/Widget"
                    && widget.get("/T").is_none()
                    && widget.get("/FT").is_none()
                {
                    widgets.push(id);
                } else {
                    nested = true;
                    self.visit(objects, id, &name, depth + 1, attrs)?;
                }
            }
            if nested {
                if !widgets.is_empty() {
                    return Err("Mixed widgets and fields".into());
                }
                return Ok(());
            }
        }
        let ff = attrs.flags;
        let kind = match attrs.ft {
            Some("/Tx") => "text",
            Some("/Btn") if ff & (1 << 16) != 0 => return Ok(()),
            Some("/Btn") if ff & (1 << 15) != 0 => "radio",
            Some("/Btn") => "checkbox",
            Some("/Ch") => "choice",
            Some("/Sig") if attrs.value.is_some_and(|v| !v.is_null()) => {
                return Err("Cannot rewrite signed forms".into());
            }
            _ => return Ok(()),
        };
        if self.fields.len() >= 500 {
            return Err("More than 500 PDF fields".into());
        }
        let mut readonly =
            ff & 1 != 0 || attrs.value.is_some_and(|v| !v.is_string() && !v.is_null());
        let value = attrs
            .value
            .map(|v| {
                v.as_str()
                    .and_then(|s| s.strip_prefix('/'))
                    .map(str::to_owned)
                    .unwrap_or_else(|| qpdf_str(v))
            })
            .unwrap_or_default();
        let mut options = Vec::new();
        let mut states = json!({});
        if kind == "choice" {
            readonly |= ff & (1 << 21) != 0;
            if let Some(items) = attrs.options.and_then(Value::as_array) {
                if items.len() > 2000 {
                    return Err("Too many PDF choices".into());
                }
                for item in items {
                    let opt = qpdf_resolve(objects, item).ok_or("Missing choice")?;
                    let export = opt.as_array().and_then(|a| a.first()).unwrap_or(opt);
                    if !export.as_str().is_some_and(|s| s.starts_with("u:")) {
                        readonly = true;
                    }
                    options.push(qpdf_str(export));
                }
            }
            readonly |= options.is_empty() && ff & (1 << 18) == 0;
        } else if kind == "text" {
            // Passwords, file selectors and rich text need dedicated editors.
            readonly |= ff & ((1 << 13) | (1 << 20) | (1 << 25)) != 0 || dict.get("/RV").is_some();
        }
        if widgets.is_empty() {
            widgets.push(node);
        }
        for id in &widgets {
            if *id != node
                && (!id.ends_with(" R")
                    || self.seen.len() >= 4096
                    || !self.seen.insert(id.to_string()))
            {
                return Err("Invalid or shared PDF widget".into());
            }
            if !matches!(kind, "radio" | "checkbox") {
                continue;
            }
            let widget = &objects[format!("obj:{id}")]["value"];
            let normal = qpdf_resolve(objects, &widget["/AP"])
                .and_then(|ap| qpdf_resolve(objects, &ap["/N"]))
                .and_then(Value::as_object);
            let mut names = normal
                .into_iter()
                .flat_map(|m| m.keys())
                .filter_map(|k| k.strip_prefix('/'))
                .filter(|s| *s != "Off");
            if let Some(state) = names.next() {
                readonly |= names.next().is_some() || state.is_empty();
                states[*id] = json!(state);
                if !options.iter().any(|s| s == state) {
                    options.push(state.to_owned());
                }
            } else {
                readonly = true;
            }
        }
        if kind == "checkbox" {
            readonly |= options.len() != 1;
        }
        self.fields
            .push(json!({"ref":node,"name":name,"kind":kind,"value":value,
            "readonly":readonly,"onState":options.first(),"options":options,"states":states,
            "widgets":widgets,"maxLen":attrs.limit,"multiline":kind=="text" && ff & (1<<12)!=0}));
        Ok(())
    }
}

fn form_fields(doc: &Value) -> Result<Vec<Value>> {
    let objects = &doc["qpdf"][1];
    let root = qpdf_resolve(objects, &objects["trailer"]["value"]["/Root"])
        .ok_or("Missing PDF catalog")?;
    let af = qpdf_resolve(objects, &root["/AcroForm"]).ok_or("Missing PDF form dictionary")?;
    if !af["/XFA"].is_null() {
        return Err("XFA forms cannot be safely edited".into());
    }
    if !root["/Perms"]["/DocMDP"].is_null() || af["/SigFlags"].as_u64().unwrap_or(0) & 1 != 0 {
        return Err("Cannot rewrite a signed or signature-enabled PDF".into());
    }
    let mut form = Form::default();
    if !af.is_null() {
        let list = qpdf_resolve(objects, &af["/Fields"])
            .and_then(Value::as_array)
            .ok_or("Invalid PDF field list")?;
        for item in list {
            form.visit(
                objects,
                item.as_str().ok_or("Unsupported direct field")?,
                "",
                0,
                Attributes::default(),
            )?;
        }
    }
    Ok(form.fields)
}

fn forms_snapshot(src: &str, staged: &Path) -> Result<(std::path::PathBuf, Value, String)> {
    if fs::metadata(src)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    let source = staged.with_extension("form-src.pdf");
    fs::copy(src, &source)?;
    let meta = staged.with_extension("form-meta.json");
    run(Command::new("qpdf")
        .args(["--json=2", "--json-key=qpdf", "--json-stream-data=none"])
        .arg(&source)
        .stdout(File::create(&meta)?))?;
    if fs::metadata(&meta)?.len() > 32 << 20 {
        return Err("PDF metadata exceeds 32 MiB".into());
    }
    let bytes = fs::read(&meta)?;
    use std::io::Read;
    let mut input = File::open(&source)?;
    let mut digest = openssl::sha::Sha256::new();
    let mut buf = [0; 65536];
    loop {
        let count = input.read(&mut buf)?;
        if count == 0 {
            break;
        }
        digest.update(&buf[..count]);
    }
    let revision = digest
        .finish()
        .iter()
        .map(|b| format!("{b:02x}"))
        .collect::<String>();
    let doc: Value = serde_json::from_slice(&bytes)?;
    if !doc["qpdf"][1]["trailer"]["value"]["/Encrypt"].is_null() {
        return Err("Encrypted documents require an unlocked copy first".into());
    }
    Ok((source, doc, revision))
}

/// Inspect interactive AcroForm fields (XFA excluded) into a JSON manifest.
pub fn list_forms(src: &str, staged: &Path) -> Result<()> {
    let (_source, doc, revision) = forms_snapshot(src, staged)?;
    let fields = form_fields(&doc)?;
    serde_json::to_writer(
        File::create(staged)?,
        &json!({"revision": revision, "fields": fields}),
    )?;
    Ok(())
}

/// Inspect existing PDF /Info metadata and document summary as JSON.
pub fn read_metadata(src: &str, staged: &Path) -> Result<()> {
    if fs::metadata(src)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    let meta = staged.with_extension("info.json");
    run(Command::new("qpdf")
        .args([
            "--json=2",
            "--json-key=qpdf",
            "--json-key=pages",
            "--json-stream-data=none",
        ])
        .arg(src)
        .stdout(File::create(&meta)?))?;
    if fs::metadata(&meta)?.len() > 32 << 20 {
        return Err("PDF metadata exceeds 32 MiB".into());
    }
    let doc: Value = serde_json::from_slice(&fs::read(&meta)?)?;
    let objects = &doc["qpdf"][1];
    let encrypted = !objects["trailer"]["value"]["/Encrypt"].is_null();
    let pages = doc["pages"].as_array().map(|a| a.len()).unwrap_or(0);
    let info_obj = objects["trailer"]["value"]["/Info"]
        .as_str()
        .and_then(|r| objects.get(format!("obj:{r}")))
        .and_then(|o| o.get("value"));
    let field = |k: &str| {
        info_obj
            .and_then(|d| d.get(k))
            .map(qpdf_str)
            .unwrap_or_default()
    };
    serde_json::to_writer(
        File::create(staged)?,
        &json!({
            "pages": pages,
            "encrypted": encrypted,
            "Title": field("/Title"),
            "Author": field("/Author"),
            "Subject": field("/Subject"),
            "Keywords": field("/Keywords"),
            "Creator": field("/Creator"),
            "Producer": field("/Producer"),
        }),
    )?;
    Ok(())
}

/// Fill interactive AcroForm fields from a JSON patch `{revision, values: [{ref, kind, value, onState}]}`.
#[allow(dead_code)] // Pending saved-appearance validation before re-enabling the command.
pub fn fill_forms(src: &str, staged: &Path, patch_path: &str) -> Result<()> {
    if fs::metadata(patch_path)?.len() > 1 << 20 {
        return Err("Form data exceeds 1 MiB".into());
    }
    let patch_doc: Value = serde_json::from_slice(&fs::read(patch_path)?)?;
    let (source, mut doc, revision) = forms_snapshot(src, staged)?;
    let expected = patch_doc["revision"].as_str().unwrap_or("");
    if expected != revision {
        return Err("PDF changed since form was opened. Reopen the form dialog.".into());
    }
    let values = patch_doc["values"]
        .as_array()
        .ok_or("Missing form values")?;
    let mut updates = json!({});
    let objects = &doc["qpdf"][1];
    let fields = form_fields(&doc)?;
    if values.is_empty() || values.len() > fields.len() {
        return Err("Invalid number of field changes".into());
    }
    for item in values {
        let r = item["ref"].as_str().ok_or("Missing field reference")?;
        let field = fields
            .iter()
            .find(|f| f["ref"] == r)
            .ok_or("Unknown field")?;
        if field["readonly"] != false || field["kind"] != item["kind"] {
            return Err("Read-only or mismatched field".into());
        }
        let key = format!("obj:{r}");
        if updates.get(&key).is_some() {
            return Err("Duplicate field change".into());
        }
        let kind = field["kind"].as_str().unwrap();
        let val = item["value"].as_str().ok_or("Missing field value")?;
        if val.len() > 4096
            || val.chars().any(|c| {
                c.is_control() && !(field["multiline"] == true && matches!(c, '\r' | '\n' | '\t'))
            })
            || field["maxLen"]
                .as_u64()
                .is_some_and(|n| val.chars().count() as u64 > n)
        {
            return Err("Invalid form field value or length".into());
        }
        let opts = field["options"].as_array().unwrap();
        if (kind == "radio" || (kind == "choice" && !opts.is_empty()))
            && !opts.iter().any(|s| s == val)
        {
            return Err("Invalid form selection".into());
        }
        let button = matches!(kind, "checkbox" | "radio");
        let state = if kind == "checkbox" {
            match val {
                "1" | "true" => field["onState"].as_str().ok_or("Missing checkbox state")?,
                "0" | "false" => "Off",
                _ => return Err("Invalid checkbox value".into()),
            }
        } else {
            val
        };
        updates[&key] = objects[&key].clone();
        let dict = updates[&key]["value"]
            .as_object_mut()
            .ok_or("Invalid field")?;
        dict.insert(
            "/V".into(),
            if button {
                json!(format!("/{state}"))
            } else {
                json!(format!("u:{val}"))
            },
        );
        if kind == "choice" {
            dict.remove("/I");
        }
        for widget in field["widgets"].as_array().unwrap() {
            let id = widget.as_str().unwrap();
            let wk = format!("obj:{id}");
            if id != r {
                updates[&wk] = objects[&wk].clone();
            }
            let w = updates[&wk]["value"]
                .as_object_mut()
                .ok_or("Invalid widget")?;
            if button {
                w.insert(
                    "/AS".into(),
                    if field["states"][id] == state {
                        json!(format!("/{state}"))
                    } else {
                        json!("/Off")
                    },
                );
            } else {
                w.remove("/AP");
            }
        }
    }
    // Set /NeedAppearances true on /AcroForm so readers draw updated field text.
    if let Some(root_ref) = objects["trailer"]["value"]["/Root"].as_str() {
        let root_val = objects
            .get(format!("obj:{root_ref}"))
            .and_then(|o| o.get("value"));
        if let Some(af_val) = root_val.and_then(|d| d.get("/AcroForm")) {
            if let Some(af_ref) = af_val.as_str().filter(|s| s.ends_with(" R")) {
                let af_key = format!("obj:{af_ref}");
                if let Some(mut af_entry) = objects.get(&af_key).cloned() {
                    if let Some(m) = af_entry["value"].as_object_mut() {
                        m.insert("/NeedAppearances".into(), json!(true));
                    }
                    updates[af_key] = af_entry;
                }
            } else if af_val.is_object() {
                let root_key = format!("obj:{root_ref}");
                if let Some(mut root_entry) = objects.get(&root_key).cloned() {
                    if let Some(m) = root_entry["value"]["/AcroForm"].as_object_mut() {
                        m.insert("/NeedAppearances".into(), json!(true));
                    }
                    updates[root_key] = root_entry;
                }
            }
        }
    }
    doc["qpdf"][1] = updates;
    let update_file = staged.with_extension("form-patch.json");
    serde_json::to_writer(File::create(&update_file)?, &doc)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg(format!("--update-from-json={}", update_file.display()))
        .arg(staged))
}

/// Resize all pages' MediaBox (and CropBox if present) to a standard preset or WxH in points.
pub fn resize_pages(src: &str, staged: &Path, spec: &str, fit: bool) -> Result<()> {
    let source = fs::canonicalize(src)?;
    if fs::metadata(&source)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    let trimmed = spec.trim();
    let (w, h) = match trimmed.to_ascii_lowercase().as_str() {
        "a4" => (595.0, 842.0),
        "letter" => (612.0, 792.0),
        "a3" => (842.0, 1191.0),
        "legal" => (612.0, 1008.0),
        _ => {
            let parts: Vec<&str> = trimmed.split(['x', 'X', ':', ',']).collect();
            if parts.len() != 2 {
                return Err("Use A4, Letter, A3, Legal, or WxH in points".into());
            }
            let pw: f64 = parts[0].trim().parse()?;
            let ph: f64 = parts[1].trim().parse()?;
            if !pw.is_finite()
                || !ph.is_finite()
                || !(72.0..=14400.0).contains(&pw)
                || !(72.0..=14400.0).contains(&ph)
            {
                return Err("Page dimensions must be 72–14400 pt".into());
            }
            (pw, ph)
        }
    };
    let meta = staged.with_extension("resize-meta.json");
    run(Command::new("qpdf")
        .args([
            "--json=2",
            "--json-key=qpdf",
            "--json-key=pages",
            "--json-stream-data=none",
        ])
        .arg(&source)
        .stdout(File::create(&meta)?))?;
    if meta.metadata()?.len() > 32 << 20 {
        return Err("PDF metadata exceeds 32 MiB".into());
    }
    let mut doc: Value = serde_json::from_slice(&fs::read(&meta)?)?;
    if !doc["qpdf"][1]["trailer"]["value"]["/Encrypt"].is_null() {
        return Err("Encrypted documents require an unlocked copy first".into());
    }
    if fit {
        super::pdf_crop::fit_pages(&mut doc, w, h)?;
    } else {
        let mut updates = json!({});
        for page in doc["pages"].as_array().ok_or("Missing pages")? {
            let key = page["object"].as_str().ok_or("Missing page id")?;
            let id = format!("obj:{key}");
            let mut entry = doc["qpdf"][1]
                .get(&id)
                .ok_or("Missing page object")?
                .clone();
            let dict = entry["value"]
                .as_object_mut()
                .ok_or("Invalid page object")?;
            dict.insert("/MediaBox".into(), json!([0, 0, w, h]));
            dict.insert("/CropBox".into(), json!([0, 0, w, h]));
            updates[id] = entry;
        }
        doc["qpdf"][1] = updates;
    }
    let patch = staged.with_extension("resize-patch.json");
    serde_json::to_writer(File::create(&patch)?, &doc)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg(format!("--update-from-json={}", patch.display()))
        .arg(staged))
}

fn collect_outlines(items: &[Value], out: &mut Vec<Value>, depth: usize) -> Result<()> {
    for item in items {
        if depth > 16 || out.len() == 500 {
            return Err("The outline editor supports 500 bookmarks and 16 nesting levels".into());
        }
        let title = item["title"]
            .as_str()
            .map(str::trim)
            .filter(|s| !s.is_empty() && !s.contains(['\n', '\r', '\0']))
            .ok_or("Cannot edit blank or multiline bookmark titles")?;
        let page = item["destpageposfrom1"]
            .as_u64()
            .filter(|n| *n > 0)
            .ok_or("Non-page bookmark actions require the original PDF")?;
        out.push(json!({"title": title, "page": page, "depth":depth}));
        if let Some(kids) = item["kids"].as_array() {
            collect_outlines(kids, out, depth + 1)?;
        }
    }
    Ok(())
}

// Node 0 is the outline dictionary. The rest are numbered in document order.
#[derive(Default)]
struct Outline {
    parent: usize,
    previous: Option<usize>,
    next: Option<usize>,
    children: Vec<usize>,
    descendants: usize,
}

fn outline_tree(items: &[Value]) -> Result<Vec<Outline>> {
    if items.len() > 500 {
        return Err("At most 500 bookmarks per copy".into());
    }
    let mut nodes = vec![Outline::default()];
    let mut path = vec![0];
    for item in items {
        let depth = item
            .get("depth")
            .map_or(Some(0), Value::as_u64)
            .filter(|v| *v <= 16 && *v < path.len() as u64)
            .ok_or("Invalid bookmark nesting")? as usize;
        path.truncate(depth + 1);
        let parent = path[depth];
        let previous = nodes[parent].children.last().copied();
        let index = nodes.len();
        if let Some(sibling) = previous {
            nodes[sibling].next = Some(index);
        }
        nodes[parent].children.push(index);
        for &ancestor in &path {
            nodes[ancestor].descendants += 1;
        }
        nodes.push(Outline {
            parent,
            previous,
            ..Outline::default()
        });
        path.push(index);
    }
    Ok(nodes)
}

/// Read PDF outline bookmarks into a compact JSON file.
pub fn read_bookmarks(src: &str, staged: &Path) -> Result<()> {
    let source = fs::canonicalize(src)?;
    let meta = staged.with_extension("bm-meta.json");
    run(Command::new("qpdf")
        .args(["--json=2", "--json-key=outlines", "--json-stream-data=none"])
        .arg(&source)
        .stdout(File::create(&meta)?))?;
    if meta.metadata()?.len() > 32 << 20 {
        return Err("Outline metadata too large".into());
    }
    let doc: Value = serde_json::from_slice(&fs::read(&meta)?)?;
    let mut bookmarks = Vec::new();
    if let Some(items) = doc["outlines"].as_array() {
        collect_outlines(items, &mut bookmarks, 0)?;
    }
    serde_json::to_writer(File::create(staged)?, &json!({ "bookmarks": bookmarks }))?;
    Ok(())
}

/// Write nested PDF outline bookmarks from a JSON file `{ "bookmarks": [{ "title": ..., "page": 1 }] }`.
pub fn write_bookmarks(src: &str, staged: &Path, patch_path: &str) -> Result<()> {
    let source = fs::canonicalize(src)?;
    if fs::metadata(&source)?.len() > 512 << 20 || fs::metadata(patch_path)?.len() > (1 << 20) {
        return Err("Input exceeds limits".into());
    }
    let patch_doc: Value = serde_json::from_slice(&fs::read(patch_path)?)?;
    let items = patch_doc["bookmarks"]
        .as_array()
        .ok_or("Missing bookmarks array")?;
    let meta = staged.with_extension("bm-src.json");
    run(Command::new("qpdf")
        .args([
            "--json=2",
            "--json-key=qpdf",
            "--json-key=pages",
            "--json-stream-data=none",
        ])
        .arg(&source)
        .stdout(File::create(&meta)?))?;
    if meta.metadata()?.len() > 32 << 20 {
        return Err("Outline metadata too large".into());
    }
    let mut doc: Value = serde_json::from_slice(&fs::read(&meta)?)?;
    if !doc["qpdf"][1]["trailer"]["value"]["/Encrypt"].is_null() {
        return Err("Encrypted documents require an unlocked copy first".into());
    }
    let pages = doc["pages"].as_array().ok_or("Missing pages")?.clone();
    let page_count = pages.len();
    if page_count == 0 {
        return Err("PDF has no pages".into());
    }
    let root_ref = doc["qpdf"][1]["trailer"]["value"]["/Root"]
        .as_str()
        .ok_or("Missing /Root")?
        .to_string();
    let root_key = format!("obj:{root_ref}");
    let mut root_entry = doc["qpdf"][1][&root_key].clone();
    let next_id = doc["qpdf"][0]["maxobjectid"]
        .as_u64()
        .filter(|n| *n < (i32::MAX - 502) as u64)
        .ok_or("Invalid PDF object count")?
        + 1;
    let mut updates = json!({});
    let root = root_entry["value"]
        .as_object_mut()
        .ok_or("Invalid catalog")?;
    if items.is_empty() {
        root.remove("/Outlines");
    } else {
        let tree = outline_tree(items)?;
        let reference = |i: usize| format!("{} 0 R", next_id + i as u64);
        root.insert("/Outlines".into(), json!(reference(0)));
        for (i, node) in tree.iter().enumerate() {
            let mut entry = if i == 0 {
                json!({"/Type":"/Outlines"})
            } else {
                let input = &items[i - 1];
                let title = input["title"]
                    .as_str()
                    .map(str::trim)
                    .filter(|s| !s.is_empty() && !s.contains(['\n', '\r', '\0']))
                    .ok_or("Expected a nonempty single-line bookmark title")?;
                let page = input["page"]
                    .as_u64()
                    .filter(|n| (1..=page_count as u64).contains(n))
                    .ok_or("Bookmark outside the document")? as usize;
                let target = pages[page - 1]["object"]
                    .as_str()
                    .ok_or("Missing page ref")?;
                json!({"/Title": format!("u:{title}"), "/Parent": reference(node.parent),
                       "/Dest": [target, "/Fit"]})
            };
            if let Some(prev) = node.previous {
                entry["/Prev"] = json!(reference(prev));
            }
            if let Some(next) = node.next {
                entry["/Next"] = json!(reference(next));
            }
            if let (Some(first), Some(last)) = (node.children.first(), node.children.last()) {
                entry["/First"] = json!(reference(*first));
                entry["/Last"] = json!(reference(*last));
                entry["/Count"] = json!(node.descendants);
            }
            updates[format!("obj:{}", reference(i))] = json!({"value":entry});
        }
        doc["qpdf"][0]["maxobjectid"] = json!(next_id + items.len() as u64);
    }
    updates[root_key] = root_entry;
    doc["qpdf"][1] = updates;
    let patch = staged.with_extension("bm-patch.json");
    serde_json::to_writer(File::create(&patch)?, &doc)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg(format!("--update-from-json={}", patch.display()))
        .arg(staged))
}

/// Insert all pages from `other_src` into `src` before 1-based `at_page` (0/1 = prepend, >total = append).
pub fn insert_pages(src: &str, staged: &Path, other_src: &str, at_page: &str) -> Result<()> {
    let source = fs::canonicalize(src)?;
    let other = fs::canonicalize(other_src)?;
    if fs::metadata(&source)?.len() > 512 << 20 || fs::metadata(&other)?.len() > 512 << 20 {
        return Err("Input exceeds 512 MiB limit".into());
    }
    let out = Command::new("qpdf")
        .arg("--show-npages")
        .arg(&source)
        .output()?;
    if !out.status.success() {
        return Err("Could not read page count".into());
    }
    let total: usize = String::from_utf8_lossy(&out.stdout).trim().parse()?;
    if total == 0 {
        return Err("Source PDF has no pages".into());
    }
    let pos: usize = match at_page.trim() {
        "" | "end" | "append" => total + 1,
        v => v.parse::<usize>()?.clamp(0, total + 1),
    };
    let mut cmd = Command::new("qpdf");
    cmd.arg(&source).arg("--pages");
    if pos <= 1 {
        cmd.arg(&other).arg("1-z").arg(".").arg("1-z");
    } else if pos > total {
        cmd.arg(".").arg("1-z").arg(&other).arg("1-z");
    } else {
        cmd.arg(".").arg(format!("1-{}", pos - 1));
        cmd.arg(&other).arg("1-z");
        cmd.arg(".").arg(format!("{pos}-z"));
    }
    cmd.arg("--").arg(staged);
    run(&mut cmd)
}

/// Create a new blank or text-seeded PDF (`spec`: `<pages>|<A4|Letter|A3|Legal|WxH>`).
pub fn create_pdf(staged: &Path, spec: &str, text: &str) -> Result<()> {
    let mut parts = spec.splitn(2, '|');
    let pages: usize = parts.next().unwrap_or("1").trim().parse::<usize>()?;
    let size_spec = parts.next().unwrap_or("A4").trim();
    let (w, h) = match size_spec.to_ascii_lowercase().as_str() {
        "" | "a4" => (595.0_f64, 842.0_f64),
        "letter" => (612.0, 792.0),
        "a3" => (842.0, 1191.0),
        "legal" => (612.0, 1008.0),
        custom => {
            let (ws, hs) = custom
                .split_once('x')
                .or_else(|| custom.split_once('X'))
                .ok_or("Invalid page size")?;
            (ws.trim().parse::<f64>()?, hs.trim().parse::<f64>()?)
        }
    };
    if !(1..=200).contains(&pages) || ![w, h].iter().all(|v| (72.0..=5000.0).contains(v)) {
        return Err("Use 1–200 pages and dimensions from 72 to 5000 points".into());
    }
    if !text.is_empty() {
        if text.len() > 65536
            || super::native(
                &[
                    "seeded-pdf".into(),
                    staged.to_str().ok_or("Invalid path")?.into(),
                    pages.to_string(),
                    w.to_string(),
                    h.to_string(),
                    text.into(),
                ],
                false,
            ) != 0
        {
            return Err(
                "Cannot fit or render all text on page one. Use Docs for longer text".into(),
            );
        }
        return Ok(());
    }
    let mut objs: Vec<String> = Vec::new();
    // 1: Catalog, 2: Pages, 3: Helvetica font, then pairs of (Page, Content)
    objs.push("<< /Type /Catalog /Pages 2 0 R >>".into());
    let kids: Vec<String> = (0..pages).map(|i| format!("{} 0 R", 4 + i * 2)).collect();
    objs.push(format!(
        "<< /Type /Pages /Kids [{}] /Count {} >>",
        kids.join(" "),
        pages
    ));
    objs.push("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>".into());
    for i in 0..pages {
        let page_id = 4 + i * 2;
        let content_id = page_id + 1;
        objs.push(format!(
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {w} {h}] /Resources << /Font << /F1 3 0 R >> >> /Contents {content_id} 0 R >>"
        ));
        objs.push("<< /Length 0 >>\nstream\nendstream".into());
    }
    let mut pdf = String::from("%PDF-1.4\n");
    let mut offsets = Vec::with_capacity(objs.len() + 1);
    offsets.push(0usize);
    for (idx, body) in objs.iter().enumerate() {
        offsets.push(pdf.len());
        pdf.push_str(&format!("{} 0 obj\n{}\nendobj\n", idx + 1, body));
    }
    let xref_pos = pdf.len();
    pdf.push_str(&format!(
        "xref\n0 {}\n0000000000 65535 f \n",
        objs.len() + 1
    ));
    for off in offsets.iter().skip(1) {
        pdf.push_str(&format!("{off:010} 00000 n \n"));
    }
    pdf.push_str(&format!(
        "trailer\n<< /Size {} /Root 1 0 R >>\nstartxref\n{xref_pos}\n%%EOF\n",
        objs.len() + 1
    ));
    fs::write(staged, pdf.as_bytes())?;
    Ok(())
}
