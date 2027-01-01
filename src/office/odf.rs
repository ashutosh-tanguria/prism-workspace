//! Content-only OpenDocument copies. Never resolve external package resources.
use super::{File, Node, Path, Result, Value, Write, grid, json, named, page, write::escape, xml};
use std::collections::BTreeMap;
use zip::{CompressionMethod, ZipWriter, write::SimpleFileOptions};

const MIME: &str = "application/vnd.oasis.opendocument.";
const NS: &str = r#"xmlns:xlink="http://www.w3.org/1999/xlink" xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" xmlns:of="urn:oasis:names:tc:opendocument:xmlns:of:1.2""#;

fn attr<'a>(n: Node<'a, '_>, name: &str) -> Option<&'a str> {
    n.attributes().find(|a| a.name() == name).map(|a| a.value())
}
fn repeat(n: Node, name: &str, limit: usize) -> Result<usize> {
    let count = attr(n, name).unwrap_or("1").parse()?;
    if !(1..=limit).contains(&count) {
        return Err("Invalid OpenDocument repetition".into());
    }
    Ok(count)
}
fn paragraph(n: Node, limit: usize) -> Result<String> {
    let mut text = String::new();
    if named(n, "h") {
        text.push_str(if attr(n, "outline-level") == Some("1") {
            "# "
        } else {
            "## "
        });
    }
    for child in n.descendants() {
        if child.is_text() {
            text.push_str(child.text().unwrap_or_default());
        } else if named(child, "s") {
            text.extend(std::iter::repeat_n(' ', repeat(child, "c", limit)?));
        } else if named(child, "tab") {
            text.push('\t');
        } else if named(child, "line-break") {
            text.push('\n');
        }
        if text.len() > limit {
            return Err("OpenDocument text exceeds editor limits".into());
        }
    }
    Ok(text)
}
fn lines(n: Node, notes: bool, limit: usize) -> Result<String> {
    let mut result = String::new();
    for (i, p) in n
        .descendants()
        .filter(|p| {
            (named(*p, "p") || named(*p, "h")) && p.ancestors().any(|a| named(a, "notes")) == notes
        })
        .enumerate()
    {
        if i > 0 {
            result.push('\n');
        }
        result += &paragraph(p, limit)?;
        if result.len() > limit {
            return Err("OpenDocument body too long".into());
        }
    }
    Ok(result)
}

fn cell(c: Node) -> Result<Option<(&'static str, String)>> {
    if let Some(expr) = attr(c, "formula") {
        let raw = expr
            .strip_prefix("of:=")
            .ok_or("Unsupported formula namespace")?;
        let mut formula = String::new();
        let mut rest = raw;
        while !rest.is_empty() {
            if let Some(literal) = grid::quoted_literal(rest) {
                formula += literal;
                rest = &rest[literal.len()..];
            } else if let Some(after) = rest.strip_prefix('[') {
                let (refs, tail) = after.split_once(']').ok_or("Invalid formula reference")?;
                for (i, address) in refs.split(':').enumerate() {
                    if i > 1 {
                        return Err("Invalid reference range".into());
                    }
                    if i > 0 {
                        formula.push(':');
                    }
                    let local = address
                        .strip_prefix('.')
                        .ok_or("Non-local OpenFormula reference")?;
                    if grid::coordinates(&local.replace('$', "")).is_none() {
                        return Err("Invalid cell address".into());
                    }
                    formula += local;
                }
                rest = tail;
            } else {
                let ch = rest.chars().next().unwrap();
                formula.push(if ch == ';' { ',' } else { ch });
                rest = &rest[ch.len_utf8()..];
            }
        }
        if !grid::local_formula(&formula) {
            return Err("Unsupported OpenFormula expression".into());
        }
        return Ok(Some(("formula", format!("={formula}"))));
    }
    let pair = match attr(c, "value-type") {
        Some("float" | "currency" | "percentage") => {
            let n = attr(c, "value").ok_or("Missing numeric value")?;
            if !grid::number(n) {
                return Err("Invalid number".into());
            }
            ("number", n.to_owned())
        }
        Some("date") => (
            "date",
            attr(c, "date-value").ok_or("Missing date")?.to_owned(),
        ),
        Some("boolean") => (
            "boolean",
            match attr(c, "boolean-value") {
                Some("true" | "1") => "TRUE",
                Some("false" | "0") => "FALSE",
                _ => return Err("Invalid boolean".into()),
            }
            .to_owned(),
        ),
        Some("string") | None => {
            let value = if let Some(v) = attr(c, "string-value") {
                v.to_owned()
            } else {
                lines(c, false, 1024)?
            };
            if value.is_empty() && attr(c, "value-type").is_none() {
                return Ok(None);
            }
            ("text", value)
        }
        _ => return Err("Unsupported OpenDocument cell type".into()),
    };
    Ok(Some(pair))
}

fn sheet(table: Node, budget: &mut usize) -> Result<Value> {
    let name = attr(table, "name").ok_or("Unnamed sheet")?;
    if name.len() > 128 {
        return Err("Sheet name too long".into());
    }
    let mut p = page(name);
    p["cellTypes"] = json!({});
    let mut row = 0;
    let mut filled = 0;
    for tr in table.descendants().filter(|n| named(*n, "table-row")) {
        let height = repeat(tr, "number-rows-repeated", grid::ROWS)?;
        if row + height > grid::ROWS {
            return Err("Too many rows".into());
        }
        let mut col = 0;
        for c in tr
            .children()
            .filter(|n| named(*n, "table-cell") || named(*n, "covered-table-cell"))
        {
            let width = repeat(c, "number-columns-repeated", grid::COLS)?;
            if col + width > grid::COLS {
                return Err("Too many columns".into());
            }
            if let Some((kind, value)) = cell(c)? {
                let count = width.checked_mul(height).ok_or("Invalid repeated cell")?;
                if count > grid::MAX_CELLS - filled
                    || value.len() > 1024
                    || (kind == "formula" && count > 1)
                {
                    return Err("Repeated formulas or excessive sheet expansion require compatibility preview".into());
                }
                filled += count;
                *budget = budget
                    .checked_sub(count * (value.len() + 64))
                    .ok_or("ODF expansion limit")?;
                for y in row..row + height {
                    for x in col..col + width {
                        let key = grid::address(x, y);
                        p["cells"][&key] = value.clone().into();
                        p["cellTypes"][&key] = kind.into();
                    }
                }
            }
            col += width;
        }
        row += height;
    }
    Ok(p)
}

fn points(frame: Node, key: &str, min: f64) -> Result<f64> {
    let raw = attr(frame, key).ok_or("Missing ODP frame dimension")?;
    for (unit, scale) in [
        ("pt", 1.),
        ("cm", 72. / 2.54),
        ("mm", 72. / 25.4),
        ("in", 72.),
        ("pc", 12.),
    ] {
        if let Some(n) = raw.strip_suffix(unit) {
            let v = n.parse::<f64>()? * scale;
            if (min..=1600.).contains(&v) {
                return Ok(v);
            }
        }
    }
    Err("Unsupported ODP geometry — use compatibility preview".into())
}

fn presentation_page(pkg: &mut super::Package, slide: Node, budget: &mut usize) -> Result<Value> {
    let mut layers = Vec::new();
    let mut body = Vec::new();
    for frame in slide.children().filter(Node::is_element) {
        if named(frame, "notes") || named(frame, "title") || named(frame, "desc") {
            continue;
        }
        if !named(frame, "frame") || attr(frame, "transform").is_some() {
            return Err("Complex ODP drawing requires compatibility preview".into());
        }
        let mut contents = frame.children().filter(Node::is_element);
        let item = contents.next().ok_or("Empty ODP frame")?;
        if contents.any(|n| !named(n, "title") && !named(n, "desc")) {
            return Err("Multiple ODP frame objects require compatibility preview".into());
        }
        let mut layer = if named(item, "image") {
            let path = attr(item, "href").ok_or("Missing ODP image reference")?;
            let path = path.strip_prefix("./").unwrap_or(path);
            if path.contains([':', '\\', '%', '?', '#'])
                || path.split('/').any(|s| matches!(s, "" | "." | ".."))
            {
                return Err("Only internal ODP images are editable".into());
            }
            super::pictures::decode(pkg, path, budget)?
        } else if named(item, "text-box") {
            let text = lines(item, false, 65536)?;
            if attr(frame, "name") == Some("PRISM Body")
                || attr(frame, "width").is_none()
                || text.len() > 4096
            {
                body.push(text);
                continue;
            }
            json!({"type":2,"text":text,"bold":0})
        } else {
            return Err("Unknown ODP frame object requires compatibility preview".into());
        };
        if layers.len() >= 64 {
            return Err("Too many ODP layers".into());
        }
        for (key, name, min) in [
            ("x", "x", -1200.),
            ("y", "y", -1200.),
            ("w", "width", 1.),
            ("h", "height", 1.),
        ] {
            layer[key] = points(frame, name, min)?.into();
        }
        layers.push(layer);
    }
    let text = body.join("\n");
    if text.len() > 65536 {
        return Err("ODP body exceeds editor limit".into());
    }
    let mut p = page(&text);
    p["layers"] = layers.into();
    p["notes"] = lines(slide, true, 16384)?.into();
    Ok(p)
}

pub(super) fn read(
    pkg: &mut super::Package,
    mime: &str,
    content: &str,
    output: &Path,
) -> Result<()> {
    let doc = xml(content)?;
    let root = doc.root_element();
    if root
        .descendants()
        .any(|n| n.ancestors().take(65).count() > 64)
    {
        return Err("Excessive XML nesting".into());
    }
    if root.descendants().any(|n| {
        n.is_element()
            && matches!(
                n.tag_name().name(),
                "object"
                    | "object-ole"
                    | "binary-data"
                    | "plugin"
                    | "script"
                    | "event-listener"
                    | "tracked-changes"
                    | "custom-shape"
                    | "annotation"
                    | "chart"
            )
    }) {
        return Err("Embedded objects or changes require compatibility preview".into());
    }
    let body = root
        .children()
        .find(|n| named(*n, "body"))
        .and_then(|b| b.children().find(Node::is_element))
        .ok_or("Missing OpenDocument body")?;
    let ty = body.tag_name().name();
    if mime.trim() != format!("{MIME}{ty}") {
        return Err("OpenDocument media type mismatch".into());
    }
    for img in root.descendants().filter(|n| named(*n, "image")) {
        if ty != "presentation"
            || !img.parent().is_some_and(|f| {
                named(f, "frame")
                    && f.parent()
                        .is_some_and(|p| named(p, "page") && p.parent() == Some(body))
            })
        {
            return Err("Nested images require compatibility preview".into());
        }
    }
    let mut pages = Vec::new();
    let mut budget = 24usize << 20;
    let (kind, layout) = match ty {
        "text" => {
            let mut text = String::new();
            let mut first = true;
            for node in body
                .descendants()
                .filter(|n| named(*n, "p") || named(*n, "h") || named(*n, "table"))
            {
                if node.ancestors().skip(1).any(|a| named(a, "table")) {
                    continue;
                }
                if named(node, "table") {
                    if node.descendants().skip(1).any(|n| named(n, "table")) {
                        return Err("Nested text tables require compatibility preview".into());
                    }
                    let mut rows_out: Vec<Vec<String>> = Vec::new();
                    let mut max_cols = 0usize;
                    for tr in node.children().filter(|n| named(*n, "table-row")) {
                        let mut cells = Vec::new();
                        for tc in tr.children().filter(|n| named(*n, "table-cell")) {
                            let val = lines(tc, false, 4096)?
                                .replace(['\n', '\r'], " ")
                                .replace('|', "/");
                            let span = attr(tc, "number-columns-spanned")
                                .and_then(|s| s.parse::<usize>().ok())
                                .unwrap_or(1)
                                .clamp(1, 12);
                            cells.push(val);
                            for _ in 1..span {
                                cells.push(String::new());
                            }
                            if cells.len() > 12 {
                                return Err("ODT table exceeds 12 columns".into());
                            }
                        }
                        if !cells.is_empty() {
                            max_cols = max_cols.max(cells.len());
                            rows_out.push(cells);
                        }
                    }
                    for mut r in rows_out {
                        r.resize(max_cols, String::new());
                        let line = format!("|{}|", r.join("|"));
                        if !first {
                            text.push('\n');
                        }
                        text += &line;
                        first = false;
                        if text.len() > 65536 {
                            return Err("OpenDocument body too long".into());
                        }
                    }
                    continue;
                }
                let line = paragraph(node, 65536)?;
                if !first
                    && (attr(node, "style-name") == Some("PrismPage")
                        || text.len() + 1 + line.len() > 65536)
                {
                    pages.push(page(&text));
                    text.clear();
                    first = true;
                }
                if !first {
                    text.push('\n');
                }
                text += &line;
                first = false;
                if pages.len() >= 100 {
                    return Err("Too many pages".into());
                }
            }
            pages.push(page(&text));
            (0, 0)
        }
        "presentation" => {
            for slide in body.children().filter(|n| named(*n, "page")) {
                if pages.len() >= 100 {
                    return Err("Too many slides".into());
                }
                pages.push(presentation_page(pkg, slide, &mut budget)?);
            }
            let layout = attr(body, "layout")
                .and_then(|s| s.parse::<usize>().ok())
                .filter(|i| *i < 8)
                .unwrap_or(2);
            (1, layout)
        }
        "spreadsheet" => {
            for table in body.children().filter(|n| named(*n, "table")) {
                if pages.len() >= 100 {
                    return Err("Too many sheets".into());
                }
                pages.push(sheet(table, &mut budget)?);
            }
            (3, 1)
        }
        _ => return Err("Unsupported OpenDocument type".into()),
    };
    if pages.is_empty() {
        return Err("No editable content".into());
    }
    let bytes = serde_json::to_vec(&json!({"prism":1,"kind":kind,"layout":layout,"pages":pages}))?;
    if bytes.len() > 32 << 20 {
        return Err("Project too large".into());
    }
    File::create(output)?.write_all(&bytes)?;
    Ok(())
}

fn paragraphs(raw: &str, page_break: bool, headings: bool) -> Result<String> {
    let mut out = String::new();
    for (i, line) in raw.split('\n').enumerate() {
        let (tag, level, text) = if headings && line.starts_with("# ") {
            ("h", " text:outline-level=\"1\"", &line[2..])
        } else if headings && line.starts_with("## ") {
            ("h", " text:outline-level=\"2\"", &line[3..])
        } else {
            ("p", "", line)
        };
        let style = if i == 0 && page_break {
            " text:style-name=\"PrismPage\""
        } else {
            ""
        };
        let value = escape(text)?
            .replace(' ', "<text:s/>")
            .replace('\t', "<text:tab/>");
        out += &format!("<text:{tag}{level}{style}>{value}</text:{tag}>");
    }
    Ok(out)
}
fn formula(raw: &str) -> Result<String> {
    let mut rest = raw
        .strip_prefix('=')
        .filter(|s| grid::local_formula(s))
        .ok_or("Unsupported formula")?;
    let mut out = String::from("of:=");
    while !rest.is_empty() {
        if let Some(literal) = grid::quoted_literal(rest) {
            out += literal;
            rest = &rest[literal.len()..];
            continue;
        }
        let n = rest
            .bytes()
            .take_while(|c| c.is_ascii_alphanumeric() || *c == b'$')
            .count();
        if n == 0 {
            let ch = rest.chars().next().unwrap();
            out.push(if ch == ',' { ';' } else { ch });
            rest = &rest[ch.len_utf8()..];
            continue;
        }
        let (token, tail) = rest.split_at(n);
        if !tail.trim_start().starts_with('(')
            && grid::coordinates(&token.replace('$', "").to_ascii_uppercase()).is_some()
        {
            if out.ends_with("]:") {
                out.truncate(out.len() - 2);
                out += &format!(":.{}]", token.to_ascii_uppercase());
            } else {
                out += &format!("[.{}]", token.to_ascii_uppercase());
            }
        } else {
            out += token;
        }
        rest = tail;
    }
    Ok(out)
}
fn table(p: &Value) -> Result<String> {
    let cells = p["cells"].as_object().ok_or("Missing sheet cells")?;
    if cells.len() > grid::MAX_CELLS {
        return Err("Too many cells".into());
    }
    let name = escape(p["body"].as_str().ok_or("Missing sheet name")?)?;
    let mut out = format!(r#"<table:table table:name="{name}"><table:table-column/>"#);
    let mut ordered = BTreeMap::new();
    for (key, value) in cells {
        ordered.insert(
            grid::coordinates(key).ok_or("Invalid cell address")?,
            (key, value.as_str().ok_or("Invalid value")?),
        );
    }
    let (mut row, mut col) = (0, 0);
    for ((y, x), (key, raw)) in ordered {
        if y != row {
            if row != 0 {
                out += "</table:table-row>";
            }
            if y > row + 1 {
                out += &format!(
                    r#"<table:table-row table:number-rows-repeated="{}"><table:table-cell/></table:table-row>"#,
                    y - row - 1
                );
            }
            out += "<table:table-row>";
            row = y;
            col = 0;
        }
        if x > col + 1 {
            out += &format!(
                r#"<table:table-cell table:number-columns-repeated="{}"/>"#,
                x - col - 1
            );
        }
        col = x;
        if raw.len() > 1024 {
            return Err("Cell too long".into());
        }
        let ty = p["cellTypes"][key].as_str().unwrap_or_else(|| {
            if raw.starts_with('=') {
                "formula"
            } else if raw
                .parse::<f64>()
                .is_ok_and(|v| v.is_finite() && v.to_string() == raw)
            {
                "number"
            } else {
                "text"
            }
        });
        let attrs = match ty {
            "formula" => format!(r#"table:formula="{}""#, escape(&formula(raw)?)?),
            "number" if grid::number(raw) => {
                format!(r#"office:value-type="float" office:value="{raw}""#)
            }
            "boolean" if matches!(raw, "TRUE" | "FALSE") => format!(
                r#"office:value-type="boolean" office:boolean-value="{}""#,
                raw.to_lowercase()
            ),
            "date" => format!(
                r#"office:value-type="date" office:date-value="{}""#,
                escape(raw)?
            ),
            "blank" if raw.is_empty() => String::new(),
            "text" => r#"office:value-type="string""#.to_owned(),
            _ => return Err("Unsupported OpenDocument cell".into()),
        };
        let body = if ty == "formula" {
            String::new()
        } else {
            paragraphs(raw, false, false)?
        };
        out += &format!("<table:table-cell {attrs}>{body}</table:table-cell>");
        if out.len() > 32 << 20 {
            return Err("Spreadsheet export too large".into());
        }
    }
    if row == 0 {
        out += "<table:table-row><table:table-cell/>";
    }
    out += "</table:table-row></table:table>";
    Ok(out)
}

pub fn export(input: &Path, output: &Path) -> Result<()> {
    if input.metadata()?.len() > 32 << 20 {
        return Err("Project too large".into());
    }
    let root = super::read_project(input)?;
    let pages = root["pages"].as_array().ok_or("Missing pages")?;
    if root["prism"] != 1 || !(1..=100).contains(&pages.len()) {
        return Err("Expected PRISM v1".into());
    }
    let ty = match root["kind"].as_u64() {
        Some(0) => "text",
        Some(1) => "presentation",
        Some(3) => "spreadsheet",
        _ => return Err("Unsupported project kind".into()),
    };
    let mut media = Vec::new();
    let mut media_manifest = String::new();
    let mut media_left = 24usize << 20;
    let layout = root["layout"].as_u64().unwrap_or(2) as usize;
    let (width, height) = super::slides::size(layout)?;
    let layout_attr = if ty == "presentation" {
        format!(r#" xmlns:prism="urn:prism:layout:1" prism:layout="{layout}""#)
    } else {
        String::new()
    };
    let mut content = format!(
        r#"<office:document-content {NS} office:version="1.3"><office:automatic-styles><style:style style:name="PrismPage" style:family="paragraph"><style:paragraph-properties fo:break-before="page"/></style:style></office:automatic-styles><office:body><office:{ty}{layout_attr}>"#
    );
    for (i, p) in pages.iter().enumerate() {
        let layers = p["layers"].as_array();
        if ty != "presentation" && layers.is_some_and(|a| !a.is_empty()) {
            return Err("Keep PRISM or use Office export for embedded layers".into());
        }
        let raw = p["body"].as_str().ok_or("Missing body")?;
        if raw.len() > 65536 {
            return Err("Page too long".into());
        }
        match ty {
            "text" => content += &paragraphs(raw, i != 0, true)?,
            "presentation" => {
                let mut frames = String::new();
                if !raw.trim().is_empty() {
                    let body = paragraphs(raw, false, false)?;
                    frames += &format!(
                        r#"<draw:frame draw:name="PRISM Body" svg:x="1cm" svg:y="1cm" svg:width="23cm" svg:height="16cm"><draw:text-box>{body}</draw:text-box></draw:frame>"#
                    );
                }
                if let Some(arr) = layers {
                    if arr.len() > 64 {
                        return Err("Too many ODP objects".into());
                    }
                    for (j, l) in arr.iter().enumerate() {
                        let bitmap = l["type"].as_f64() == Some(4.);
                        let angle = if bitmap { "frameRotation" } else { "rotation" };
                        if (!bitmap && l["type"].as_f64() != Some(2.))
                            || l.get("tableCols").is_some()
                            || ["barChart", angle, "flipH", "flipV", "equation"]
                                .iter()
                                .any(|k| l[*k].as_f64().unwrap_or_default() != 0.)
                        {
                            return Err("ODP content copies support plain text and pictures. Use PPTX or PDF for other objects or transforms".into());
                        }
                        let coord = |k: &str, min: f64| {
                            l[k].as_f64()
                                .filter(|v| (min..=1600.).contains(v))
                                .ok_or("Invalid ODP frame geometry")
                        };
                        let (x, y, w, h) = (
                            coord("x", -1200.)?,
                            coord("y", -1200.)?,
                            coord("w", 1.)?,
                            coord("h", 1.)?,
                        );
                        let inner = if bitmap {
                            let bytes = super::pictures::png(l)?;
                            media_left = media_left
                                .checked_sub(bytes.len())
                                .ok_or("ODP image budget exceeded")?;
                            let path = format!("Pictures/slide{i}-{j}.png");
                            media_manifest += &format!(
                                r#"<manifest:file-entry manifest:full-path="{path}" manifest:media-type="image/png"/>"#
                            );
                            media.push((path.clone(), bytes));
                            format!(
                                r#"<draw:image xlink:href="{path}" xlink:type="simple" xlink:show="embed" xlink:actuate="onLoad"/>"#
                            )
                        } else {
                            let txt = l["text"]
                                .as_str()
                                .filter(|s| s.len() <= 4096)
                                .ok_or("Invalid slide text")?;
                            format!(
                                "<draw:text-box>{}</draw:text-box>",
                                paragraphs(txt, false, false)?
                            )
                        };
                        frames += &format!(
                            r#"<draw:frame svg:x="{x}pt" svg:y="{y}pt" svg:width="{w}pt" svg:height="{h}pt">{inner}</draw:frame>"#
                        );
                    }
                }
                let notes = paragraphs(p["notes"].as_str().unwrap_or_default(), false, false)?;
                content += &format!(
                    r#"<draw:page draw:name="Slide {}" draw:master-page-name="Standard">{frames}<presentation:notes><draw:frame presentation:class="notes" svg:x="1cm" svg:y="1cm" svg:width="17cm" svg:height="22cm"><draw:text-box>{notes}</draw:text-box></draw:frame></presentation:notes></draw:page>"#,
                    i + 1
                );
            }
            _ => content += &table(p)?,
        }
        if content.len() > (8 << 20) - 128 {
            return Err("ODF content exceeds the 8 MiB part limit".into());
        }
    }
    content += &format!("</office:{ty}></office:body></office:document-content>");
    let mime = format!("{MIME}{ty}");
    let manifest = format!(
        r#"<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.3"><manifest:file-entry manifest:full-path="/" manifest:media-type="{mime}" manifest:version="1.3"/><manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/><manifest:file-entry manifest:full-path="styles.xml" manifest:media-type="text/xml"/>{media_manifest}</manifest:manifest>"#
    );
    let styles = format!(
        r#"<office:document-styles {NS} office:version="1.3"><office:automatic-styles><style:page-layout style:name="Layout"><style:page-layout-properties fo:page-width="{width}pt" fo:page-height="{height}pt" style:print-orientation="landscape"/></style:page-layout></office:automatic-styles><office:master-styles><style:master-page style:name="Standard" style:page-layout-name="Layout"/></office:master-styles></office:document-styles>"#
    );
    let styles = if ty == "presentation" {
        styles
    } else {
        format!(
            r#"<office:document-styles {NS} office:version="1.3"><office:styles/></office:document-styles>"#
        )
    };
    xml(&content)?; // Never emit XML beyond the native reader’s node budget.
    let mut zip = ZipWriter::new(File::create(output)?);
    zip.start_file(
        "mimetype",
        SimpleFileOptions::default().compression_method(CompressionMethod::Stored),
    )?;
    zip.write_all(mime.as_bytes())?;
    for (name, part) in [
        ("META-INF/manifest.xml", manifest),
        ("content.xml", content),
        ("styles.xml", styles),
    ] {
        zip.start_file(name, SimpleFileOptions::default())?;
        zip.write_all(part.as_bytes())?;
    }
    for (path, bytes) in media {
        zip.start_file(
            path,
            SimpleFileOptions::default().compression_method(CompressionMethod::Stored),
        )?;
        zip.write_all(&bytes)?;
    }
    zip.finish()?;
    Ok(())
}
