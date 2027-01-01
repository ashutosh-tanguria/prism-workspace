//! Lossless visual cropping. Only selected page dictionaries are updated;
//! hidden content remains in the PDF and is never treated as redacted.
use super::{Command, File, Path, Result, fs, run};
use serde_json::{Value, json};

fn selection(spec: &str, count: usize) -> Result<Vec<bool>> {
    if count == 0 || count > 100_000 || spec.len() > 1024 {
        return Err("Unsupported page count or selection".into());
    }
    let mut selected = vec![false; count];
    if matches!(spec, "all" | "") {
        selected.fill(true);
        return Ok(selected);
    }
    let page = |text: &str| -> Result<usize> {
        let n = if text.trim() == "z" {
            count
        } else {
            text.trim().parse()?
        };
        if !(1..=count).contains(&n) {
            return Err("Page outside document".into());
        }
        Ok(n - 1)
    };
    for term in spec.split(',') {
        let (a, b) = term.split_once('-').unwrap_or((term, term));
        let (a, b) = (page(a)?, page(b)?);
        if a > b {
            return Err("Use increasing page ranges".into());
        }
        selected[a..=b].fill(true);
    }
    Ok(selected)
}

fn object<'a>(objects: &'a Value, key: &str) -> Result<&'a Value> {
    objects
        .get(format!("obj:{key}"))
        .and_then(|v| v.get("value"))
        .ok_or_else(|| "Missing PDF object".into())
}

fn resolve<'a>(objects: &'a Value, v: &'a Value) -> Result<&'a Value> {
    match v.as_str() {
        Some(reference) if reference.ends_with(" R") => object(objects, reference),
        _ => Ok(v),
    }
}

fn inherited<'a>(objects: &'a Value, mut page: &'a Value, key: &str) -> Result<Option<&'a Value>> {
    for _ in 0..64 {
        if let Some(v) = page.get(key).filter(|v| !v.is_null()) {
            return Ok(Some(resolve(objects, v)?));
        }
        let Some(parent) = page.get("/Parent").and_then(Value::as_str) else {
            return Ok(None);
        };
        page = object(objects, parent)?;
    }
    Err("Invalid or excessively deep PDF page tree".into())
}

fn rectangle(objects: &Value, value: &Value) -> Result<[f64; 4]> {
    let rect = value
        .as_array()
        .filter(|v| v.len() == 4)
        .ok_or("Invalid PDF rectangle")?;
    let mut points = [0.; 4];
    for (dest, item) in points.iter_mut().zip(rect) {
        *dest = resolve(objects, item)?
            .as_f64()
            .filter(|x| x.abs() <= 1e8)
            .ok_or("Invalid PDF coordinate")?;
    }
    if points[0] > points[2] {
        points.swap(0, 2);
    }
    if points[1] > points[3] {
        points.swap(1, 3);
    }
    Ok(points)
}

fn crop_box(objects: &Value, page: &Value, mut margins: [f64; 4]) -> Result<[f64; 4]> {
    let media = rectangle(
        objects,
        inherited(objects, page, "/MediaBox")?.ok_or("Missing media bounds")?,
    )?;
    let [mut x, mut y, mut right, mut top] = media;
    if let Some(value) = inherited(objects, page, "/CropBox")? {
        let old = rectangle(objects, value)?;
        x = x.max(old[0]);
        y = y.max(old[1]);
        right = right.min(old[2]);
        top = top.min(old[3]);
    }
    let rotation = match inherited(objects, page, "/Rotate")? {
        Some(v) => v.as_i64().ok_or("Invalid page rotation")?.rem_euclid(360),
        None => 0,
    };
    if rotation % 90 != 0 {
        return Err("Invalid page rotation".into());
    }
    // Display margins are top, right, bottom, left. PDF coordinates start at the bottom left.
    margins.rotate_left((rotation / 90) as usize);
    let [t, r, b, l] = margins;
    let (w, h) = (right - x, top - y);
    let result = [x + l * w, y + b * h, right - r * w, top - t * h];
    if result[2] - result[0] < 1. || result[3] - result[1] < 1. {
        return Err("Crop would leave an empty page".into());
    }
    Ok(result)
}

// Fit the visible box without rasterizing content. Wrap each page independently,
// since multiple pages may reference the same source streams.
pub(super) fn fit_pages(doc: &mut Value, width: f64, height: f64) -> Result<()> {
    use base64::{Engine, engine::general_purpose::STANDARD};
    let mut next = doc["qpdf"][0]["maxobjectid"]
        .as_u64()
        .filter(|v| *v < 2_147_000_000)
        .ok_or("Invalid object count")?
        + 1;
    let pages = doc["pages"]
        .as_array()
        .filter(|v| !v.is_empty() && v.len() <= 100_000)
        .ok_or("Invalid page count")?;
    let objects = &doc["qpdf"][1];
    let mut updates = json!({});
    for page in pages {
        let key = page["object"].as_str().ok_or("Invalid page reference")?;
        let original = object(objects, key)?;
        let [x, y, right, top] = crop_box(objects, original, [0.; 4])?;
        let rotation = inherited(objects, original, "/Rotate")?
            .and_then(Value::as_i64)
            .unwrap_or(0);
        let (w, h) = if rotation.rem_euclid(180) == 90 {
            (height, width)
        } else {
            (width, height)
        };
        if let Some(annotations) = inherited(objects, original, "/Annots")?
            && !annotations.as_array().is_some_and(Vec::is_empty)
        {
            return Err("Fit cannot reposition interactive annotations. Keep the original or use canvas-only resize".into());
        }
        let scale = (w / (right - x)).min(h / (top - y));
        let dx = (w - (right - x) * scale) / 2. - x * scale;
        let dy = (h - (top - y) * scale) / 2. - y * scale;
        let mut streams = vec![json!(format!("{next} 0 R"))];
        let prefix = format!(
            "q\n{scale:.12} 0 0 {scale:.12} {dx:.9} {dy:.9} cm\n{x:.9} {y:.9} {:.9} {:.9} re W n\n",
            right - x,
            top - y
        );
        updates[format!("obj:{next} 0 R")] =
            json!({"stream":{"dict":{},"data":STANDARD.encode(prefix)}});
        next += 1;
        for stream in page["contents"].as_array().ok_or("Missing page contents")? {
            let id = stream.as_str().ok_or("Invalid page content")?;
            if !objects[format!("obj:{id}")]["stream"].is_object() {
                return Err("Expected a PDF content stream".into());
            }
            streams.push(stream.clone());
        }
        streams.push(json!(format!("{next} 0 R")));
        updates[format!("obj:{next} 0 R")] =
            json!({"stream":{"dict":{},"data":STANDARD.encode("\nQ\n")}});
        next += 1;
        let mut dict = original.clone();
        dict["/Contents"] = streams.into();
        dict["/MediaBox"] = json!([0, 0, w, h]);
        dict["/CropBox"] = json!([0, 0, w, h]);
        dict["/UserUnit"] = 1.into();
        for key in ["/TrimBox", "/ArtBox", "/BleedBox"] {
            if let Some(value) = original.get(key) {
                let [l, b, r, t] = rectangle(objects, resolve(objects, value)?)?;
                dict[key] = json!([
                    l * scale + dx,
                    b * scale + dy,
                    r * scale + dx,
                    t * scale + dy
                ]);
            }
        }
        updates[format!("obj:{key}")] = json!({"value":dict});
    }
    doc["qpdf"][0]["maxobjectid"] = json!(next - 1);
    doc["qpdf"][1] = updates;
    Ok(())
}

pub fn export(src: &str, staged: &Path, spec: &str) -> Result<()> {
    let (range, values) = spec
        .split_once(':')
        .ok_or("Expected pages:top,right,bottom,left in percent")?;
    let mut margins = [0.; 4];
    let mut values = values.split(',');
    for margin in &mut margins {
        let n = values
            .next()
            .ok_or("Expected four margins")?
            .parse::<u8>()?;
        if n > 95 {
            return Err("Each margin must be 0–95%".into());
        }
        *margin = f64::from(n) / 100.;
    }
    if values.next().is_some()
        || margins.iter().all(|v| *v == 0.)
        || margins[0] + margins[2] >= 1.
        || margins[1] + margins[3] >= 1.
    {
        return Err("Invalid crop margins".into());
    }

    update_pages(src, staged, range, margins, None)
}

pub fn link(src: &str, staged: &Path, spec: &str, target: &str) -> Result<()> {
    let (page, region) = spec
        .split_once(':')
        .ok_or("Expected page:left,top,width,height")?;
    let page = page.trim().parse::<usize>()?.to_string();
    let fields = region
        .split(',')
        .map(|v| v.trim().parse::<u8>())
        .collect::<std::result::Result<Vec<_>, _>>()?;
    let [x, y, w, h]: [u8; 4] = fields.try_into().map_err(|_| "Expected four percentages")?;
    if w == 0 || h == 0 || u16::from(x) + u16::from(w) > 100 || u16::from(y) + u16::from(h) > 100 {
        return Err("Link region must fit on the page".into());
    }
    let margins = [y, 100 - x - w, 100 - y - h, x].map(|n| f64::from(n) / 100.);
    update_pages(src, staged, &page, margins, Some(target.trim()))
}

fn link_action(target: &str, pages: &[Value]) -> Result<Value> {
    if let Some(rest) = target.strip_prefix('#') {
        if let Some((pstr, spec)) = rest.split_once(':') {
            let page = pstr
                .parse::<usize>()?
                .checked_sub(1)
                .and_then(|i| pages.get(i))
                .ok_or("Invalid destination page")?;
            let pref = page["object"].as_str().ok_or("Missing destination")?;
            if spec.eq_ignore_ascii_case("fitw") {
                return Ok(json!({"/S":"/GoTo","/D":[pref,"/FitH",null]}));
            }
            let parts: Vec<&str> = spec.split(',').collect();
            if parts.len() == 3 {
                let x = parts[0].trim().parse::<f64>().ok();
                let y = parts[1].trim().parse::<f64>().ok();
                let z = parts[2]
                    .trim()
                    .parse::<f64>()
                    .ok()
                    .filter(|v| *v > 0.0 && *v <= 16.0);
                return Ok(json!({"/S":"/GoTo","/D":[pref,"/XYZ",x,y,z]}));
            }
            return Err("Use #page, #page:fitw, or #page:x,y,zoom".into());
        }
        let page = rest
            .parse::<usize>()?
            .checked_sub(1)
            .and_then(|i| pages.get(i))
            .ok_or("Invalid destination page")?;
        return Ok(
            json!({"/S":"/GoTo","/D":[page["object"].as_str().ok_or("Missing destination")?,"/Fit"]}),
        );
    }
    if let Some(named) = target.strip_prefix('@') {
        if named.is_empty() || named.len() > 256 || named.chars().any(char::is_control) {
            return Err("Invalid named destination".into());
        }
        return Ok(json!({"/S":"/GoTo","/D":format!("u:{named}")}));
    }
    if let Some(addr) = target.strip_prefix("mailto:") {
        let Some((user, host)) = addr.split_once('@') else {
            return Err("Invalid mailto address".into());
        };
        if user.is_empty()
            || host.is_empty()
            || !host.contains('.')
            || target.len() > 254
            || !target.bytes().all(|c| c.is_ascii_graphic() && c != 92)
        {
            return Err("Invalid mailto address".into());
        }
        return Ok(json!({"/S":"/URI","/URI":format!("u:{target}")}));
    }
    let host = target
        .strip_prefix("https://")
        .and_then(|v| v.split(['/', '?', '#']).next())
        .unwrap_or("");
    if host.is_empty()
        || !host
            .bytes()
            .all(|c| c.is_ascii_alphanumeric() || b".-".contains(&c))
        || target.len() > 2048
        || !target.bytes().all(|c| c.is_ascii_graphic() && c != 92)
    {
        return Err(
            "Use an HTTPS URL, mailto: address, #page[:fitw|x,y,zoom] or @named dest".into(),
        );
    }
    Ok(json!({"/S":"/URI","/URI":format!("u:{target}")}))
}

fn update_pages(
    src: &str,
    staged: &Path,
    range: &str,
    margins: [f64; 4],
    target: Option<&str>,
) -> Result<()> {
    let (source, mut doc) = snapshot(src, staged)?;
    let pages = doc["pages"].as_array().ok_or("Missing PDF page tree")?;
    let selected = selection(range, pages.len())?;
    let action = target.map(|t| link_action(t, pages)).transpose()?;
    let objects = &doc["qpdf"][1];
    if !objects["trailer"]["value"]["/Encrypt"].is_null() {
        return Err("Encrypted documents require a separate unlocked copy".into());
    }
    let mut changes = Vec::new();
    for (page, take) in pages.iter().zip(selected) {
        if !take {
            continue;
        }
        let key = page["object"].as_str().ok_or("Missing page reference")?;
        let dict = object(objects, key)?;
        if dict["/Type"] != "/Page" {
            return Err("Invalid page dictionary".into());
        }
        changes.push((format!("obj:{key}"), crop_box(objects, dict, margins)?));
    }
    let mut patch = json!({});
    for (key, rect) in changes {
        let mut entry = doc["qpdf"][1][&key].take();
        if entry.is_null() {
            return Err("Duplicate page reference".into());
        }
        if let Some(action) = &action {
            let annotations = &entry["value"]["/Annots"];
            let mut existing = if annotations.is_null() {
                Vec::new()
            } else {
                resolve(&doc["qpdf"][1], annotations)?
                    .as_array()
                    .ok_or("Invalid annotation list")?
                    .clone()
            };
            existing.push(json!({"/Type":"/Annot","/Subtype":"/Link","/Rect":rect,
                "/Border":[0,0,1],"/C":[0.12,0.32,0.8],"/A":action}));
            entry["value"]["/Annots"] = Value::Array(existing);
        } else {
            entry["value"]["/CropBox"] = json!(rect);
        }
        patch[key] = entry;
    }
    doc["qpdf"][1] = patch;
    apply(&source, staged, &doc)
}

fn apply(source: &Path, staged: &Path, doc: &Value) -> Result<()> {
    let update = staged.with_extension("patch.json");
    serde_json::to_writer(File::create(&update)?, &doc)?;
    run(Command::new("qpdf")
        .arg(&source)
        .arg(format!("--update-from-json={}", update.display()))
        .arg(staged))
}

fn snapshot(src: &str, staged: &Path) -> Result<(std::path::PathBuf, Value)> {
    // Keep the exact input stable across the two qpdf passes. The staging
    // directory is private, automatically removed, and under converter limits.
    let source = staged.with_extension("source.pdf");
    if fs::metadata(src)?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    fs::copy(src, &source)?;
    let metadata = staged.with_extension("objects.json");
    run(Command::new("qpdf")
        .args([
            "--json=2",
            "--json-key=qpdf",
            "--json-key=pages",
            "--json-stream-data=none",
        ])
        .arg(&source)
        .stdout(File::create(&metadata)?))?;
    if fs::metadata(&metadata)?.len() > 32 << 20 {
        return Err("PDF object metadata exceeds 32 MiB".into());
    }
    let doc: Value = serde_json::from_slice(&fs::read(metadata)?)?;
    if !doc["qpdf"][1]["trailer"]["value"]["/Encrypt"].is_null() {
        return Err("Unlock a separate copy first".into());
    }
    Ok((source, doc))
}

fn destination(objects: &Value, entry: &Value, pages: &[Value]) -> Option<String> {
    let action = resolve(objects, &entry["/A"]).ok()?;
    if action["/S"] == "/URI" {
        let url = resolve(objects, &action["/URI"])
            .ok()?
            .as_str()?
            .strip_prefix("u:")?;
        link_action(url, pages).ok()?;
        return Some(url.to_owned());
    }
    let target = if action["/S"] == "/GoTo" {
        &action["/D"]
    } else if action.is_null() {
        &entry["/Dest"]
    } else {
        return None;
    };
    let resolved = resolve(objects, target).ok()?;
    if let Some(named) = resolved.as_str() {
        let clean = named.strip_prefix("u:").unwrap_or(named);
        return (!clean.is_empty()).then(|| format!("@{clean}"));
    }
    let arr = resolved.as_array()?;
    let page = arr.first()?.as_str()?;
    let index = pages.iter().position(|p| p["object"] == page)?;
    if arr.get(1).and_then(Value::as_str) == Some("/XYZ") && arr.len() >= 5 {
        let fmt = |v: &Value| v.as_f64().map(|x| format!("{x:.2}")).unwrap_or_default();
        return Some(format!(
            "#{}:{},{},{}",
            index + 1,
            fmt(&arr[2]),
            fmt(&arr[3]),
            fmt(&arr[4])
        ));
    }
    if arr.get(1).and_then(Value::as_str) == Some("/FitH") {
        return Some(format!("#{}:fitw", index + 1));
    }
    Some(format!("#{}", index + 1))
}

// Edits affect one page even when the source annotation array is shared.
pub fn page_links(src: &str, staged: &Path, spec: &str, replacement: Option<&str>) -> Result<()> {
    let (source, mut doc) = snapshot(src, staged)?;
    let (number, index) = spec.split_once(':').unwrap_or((spec, ""));
    let (index, expected) = index.split_once(':').unwrap_or((index, ""));
    let pages = doc["pages"].as_array().ok_or("Missing pages")?;
    let page = number
        .parse::<usize>()?
        .checked_sub(1)
        .and_then(|i| pages.get(i))
        .ok_or("Page out of bounds")?;
    let reference = page["object"].as_str().ok_or("Missing page")?;
    let key = format!("obj:{reference}");
    let objects = &doc["qpdf"][1];
    let dict = object(objects, reference)?;
    let items = resolve(objects, &dict["/Annots"])?;
    let annotations = if items.is_null() {
        &[][..]
    } else {
        items.as_array().ok_or("Invalid annotations")?.as_slice()
    };
    if annotations.len() > 8192 {
        return Err("Too many annotations on this page".into());
    }
    let revision = openssl::sha::sha256(&serde_json::to_vec(&doc)?)
        .iter()
        .map(|v| format!("{v:02x}"))
        .collect::<String>();
    if let Some(target) = replacement {
        if expected != revision {
            return Err("PDF changed. Refresh the link list.".into());
        }
        let i = index.parse::<usize>()?;
        let old = resolve(objects, annotations.get(i).ok_or("Link no longer present")?)?;
        if old["/Subtype"] != "/Link" {
            return Err("Selected annotation is not a link".into());
        }
        let mut next = annotations.to_vec();
        if target == "remove" {
            next.remove(i);
        } else {
            let rect = rectangle(objects, resolve(objects, &old["/Rect"])?)?;
            next[i] = json!({"/Type":"/Annot","/Subtype":"/Link","/Rect":rect,
                "/Border":[0,0,1],"/C":[0.12,0.32,0.8],"/A":link_action(target,pages)?});
        }
        let mut changed = doc["qpdf"][1][&key].take();
        changed["value"]["/Annots"] = Value::Array(next);
        doc["qpdf"][1] = json!({key:changed});
        return apply(&source, staged, &doc);
    }
    let mut entries = Vec::new();
    for (i, item) in annotations.iter().enumerate() {
        let item = resolve(objects, item)?;
        if item["/Subtype"] != "/Link" {
            continue;
        }
        let target = destination(objects, item, pages);
        entries.push(json!({"index":i,"target":target}));
    }
    serde_json::to_writer(
        File::create(staged)?,
        &json!({"page":number,"revision":revision,"links":entries}),
    )?;
    Ok(())
}
