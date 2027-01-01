//! Fresh, inert packages. Never copy untrusted relationships or macros.
use super::*;
#[path = "inline.rs"]
mod inline;
use zip::{ZipWriter, write::SimpleFileOptions};
pub(super) const NS: &str = "http://schemas.openxmlformats.org";
pub(super) const REL: &str = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
pub(super) fn escape(s: &str) -> Result<String> {
    if s.chars().any(|c| {
        (c < ' ' && !matches!(c, '\t' | '\n' | '\r')) || matches!(c, '\u{fffe}' | '\u{ffff}')
    }) {
        return Err("Invalid XML character".into());
    }
    Ok(s.replace('&', "&amp;")
        .replace('<', "&lt;")
        .replace('>', "&gt;")
        .replace('"', "&quot;")
        .replace('\r', "&#13;"))
}
pub(super) struct PackageWriter {
    zip: ZipWriter<File>,
    types: String,
}
impl PackageWriter {
    pub(super) fn part(&mut self, path: &str, ty: &str, body: &str) -> Result<()> {
        self.zip.start_file(path, SimpleFileOptions::default())?;
        self.zip.write_all(body.as_bytes())?;
        if !ty.is_empty() {
            self.types.push_str(&format!(r#"<Override PartName="/{path}" ContentType="application/vnd.openxmlformats-officedocument.{ty}+xml"/>"#))
        }
        Ok(())
    }
    pub(super) fn links(&mut self, path: &str, links: &str) -> Result<()> {
        self.part(
            path,
            "",
            &format!(
                r#"<Relationships xmlns="{NS}/package/2006/relationships">{links}</Relationships>"#
            ),
        )
    }
}
pub(super) fn link(i: usize, ty: &str, path: &str) -> String {
    format!(r#"<Relationship Id="rId{i}" Type="{REL}/{ty}" Target="{path}"/>"#)
}
fn sheet(p: &Value, names: &HashSet<String>) -> Result<String> {
    let rows = grid::rows(p, names)?;
    let split = |key: &str, max: usize| -> Result<usize> {
        match p.get(key) {
            None => Ok(0),
            Some(v) => v
                .as_u64()
                .filter(|n| *n < max as u64)
                .map(|n| n as usize)
                .ok_or_else(|| "Invalid frozen pane".into()),
        }
    };
    let x = split("frozenCols", grid::COLS)?;
    let y = split("frozenRows", grid::ROWS)?;
    let mut views = String::new();
    if x != 0 || y != 0 {
        let active = if x == 0 {
            "bottomLeft"
        } else if y == 0 {
            "topRight"
        } else {
            "bottomRight"
        };
        let cell = grid::address(x, y);
        views = format!(
            r#"<sheetViews><sheetView workbookViewId="0"><pane xSplit="{x}" ySplit="{y}" topLeftCell="{cell}" activePane="{active}" state="frozen"/><selection pane="{active}" activeCell="{cell}" sqref="{cell}"/></sheetView></sheetViews>"#
        );
    }
    let drawing = if p.get("chart").is_some() {
        r#"<drawing r:id="rId1"/>"#
    } else {
        ""
    };
    Ok(format!(
        r#"<worksheet xmlns:r="{REL}" xmlns="{NS}/spreadsheetml/2006/main">{views}<sheetData>{rows}</sheetData>{drawing}</worksheet>"#
    ))
}
fn notes(w: &mut PackageWriter, i: usize, raw: &str) -> Result<()> {
    if raw.is_empty() {
        return Ok(());
    }
    if raw.len() > 16384 {
        return Err("Notes exceed 16 KiB".into());
    }
    let mut paras = String::new();
    for line in escape(raw)?.split('\n') {
        paras += &format!("<a:p><a:r><a:t>{line}</a:t></a:r></a:p>")
    }
    w.links(
        &format!("ppt/notesSlides/_rels/notesSlide{i}.xml.rels"),
        &link(1, "slide", &format!("../slides/slide{i}.xml")),
    )?;
    w.part(&format!("ppt/notesSlides/notesSlide{i}.xml"),"presentationml.notesSlide",&format!(r#"<p:notes xmlns:p="{NS}/presentationml/2006/main" xmlns:a="{NS}/drawingml/2006/main"><p:cSld><p:spTree><p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/><p:sp><p:nvSpPr><p:cNvPr id="2" name="Notes"/><p:cNvSpPr/><p:nvPr><p:ph type="body" idx="1"/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/>{paras}</p:txBody></p:sp></p:spTree></p:cSld></p:notes>"#))
}
fn slide_media(
    w: &mut PackageWriter,
    i: usize,
    p: &Value,
    media: &mut HashMap<Vec<u8>, usize>,
    layout: usize,
) -> Result<String> {
    let mut rels = String::new();
    let mut pictures = String::new();
    if !p["notes"].as_str().unwrap_or("").is_empty() {
        rels += &link(
            1,
            "notesSlide",
            &format!("../notesSlides/notesSlide{i}.xml"),
        )
    }
    slides::size(layout)?;
    for (j, l) in p["layers"]
        .as_array()
        .ok_or("Missing layers")?
        .iter()
        .enumerate()
    {
        if j >= 64 {
            return Err("Too many layers".into());
        }
        let shape = j + 4;
        if l["barChart"].as_f64() == Some(1.) {
            pictures += &slides::oriented(slide_chart::write(w, l, i, j, &mut rels)?, l)?;
            continue;
        }
        if l["type"].as_f64() != Some(4.) {
            pictures += &slides::oriented(slides::object(l, p, shape)?, l)?;
            continue;
        }
        let bytes = pictures::png(l)?;
        let id = if let Some(id) = media.get(&bytes) {
            *id
        } else {
            let id = media.len() + 1;
            w.zip.start_file(
                format!("ppt/media/image{id}.png"),
                SimpleFileOptions::default().compression_method(zip::CompressionMethod::Stored),
            )?;
            w.zip.write_all(&bytes)?;
            media.insert(bytes, id);
            id
        };
        let rid = j + 2;
        rels += &link(rid, "image", &format!("../media/image{id}.png"));
        let emu = |k: &str, scale: f64| -> Result<i64> {
            Ok((l[k]
                .as_f64()
                .filter(|v| v.abs() <= 1600.)
                .ok_or("Invalid picture geometry")?
                * scale)
                .round() as i64)
        };
        let (x, y, cx, cy) = (
            emu("x", 12700.)?,
            emu("y", 12700.)?,
            emu("w", 12700.)?,
            emu("h", 12700.)?,
        );
        if cx <= 0 || cy <= 0 {
            return Err("Invalid picture size".into());
        }
        let group = slides::meta_attr(l)?;
        pictures += &slides::oriented(
            format!(
                r#"<p:pic><p:nvPicPr><p:cNvPr id="{shape}" name="Picture {shape}"{group}/><p:cNvPicPr/><p:nvPr/></p:nvPicPr><p:blipFill><a:blip xmlns:r="{REL}" r:embed="rId{rid}"/><a:stretch><a:fillRect/></a:stretch></p:blipFill><p:spPr><a:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{cx}" cy="{cy}"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></p:spPr></p:pic>"#
            ),
            l,
        )?
    }
    if !rels.is_empty() {
        w.links(&format!("ppt/slides/_rels/slide{i}.xml.rels"), &rels)?
    }
    Ok(pictures)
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
    let mut w = PackageWriter {
        zip: ZipWriter::new(File::create(output)?),
        types: format!(
            r#"<Types xmlns="{NS}/package/2006/content-types"><Default Extension="png" ContentType="image/png"/><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/>"#
        ),
    };
    let mut body = String::new();
    let mut links = String::new();
    let mut media = HashMap::new();
    let mut drawing_id = 0;
    let mut comments = String::new();
    let sheet_names: HashSet<String> = pages
        .iter()
        .enumerate()
        .map(|(index, page)| match page["body"].as_str() {
            Some(name) if !name.is_empty() => name.to_lowercase(),
            _ => format!("sheet{}", index + 1),
        })
        .collect();
    let mut names = HashSet::new();
    let kind = root["kind"].as_u64().ok_or("Missing kind")?;
    for (index, p) in pages.iter().enumerate() {
        let i = index + 1;
        let raw = p["body"].as_str().ok_or("Expected body")?;
        if raw.len() > 65536 {
            return Err("Body too large".into());
        }
        let value = escape(raw)?;
        match kind {
            0 => {
                body += &inline::document_page(
                    &mut w,
                    p,
                    &value,
                    &mut media,
                    &mut links,
                    &mut drawing_id,
                )?;
                let comment = p["notes"].as_str().unwrap_or("");
                let url = p["sourceUrl"].as_str().unwrap_or("");
                if !comment.is_empty() || !url.is_empty() {
                    body += r#"<w:p><w:pPr><w:pStyle w:val="PrismReview"/></w:pPr>"#;
                    if !url.is_empty() {
                        let host = url
                            .strip_prefix("https://")
                            .and_then(|s| s.split(['/', '?', '#']).next())
                            .unwrap_or("");
                        if url.len() > 2048
                            || host.is_empty()
                            || host.contains('@')
                            || url.contains('\\')
                            || url.chars().any(|c| c.is_whitespace() || c.is_control())
                        {
                            return Err("Enter a valid HTTPS page source".into());
                        }
                        let safe = escape(url)?;
                        links += &format!(
                            r#"<Relationship Id="source{i}" Type="{REL}/hyperlink" Target="{safe}" TargetMode="External"/>"#
                        );
                        body += &format!(
                            r#"<w:hyperlink r:id="source{i}"><w:r><w:rPr><w:color w:val="245AAF"/><w:u w:val="single"/></w:rPr><w:t>{safe}</w:t></w:r></w:hyperlink>"#
                        );
                    }
                    if !comment.is_empty() {
                        if comment.len() > 16384 {
                            return Err("Comment too long".into());
                        }
                        comments += &format!(r#"<w:comment w:id="{i}" w:author="PRISM">"#);
                        for line in comment.split('\n') {
                            comments += &format!(
                                r#"<w:p><w:r><w:t xml:space="preserve">{}</w:t></w:r></w:p>"#,
                                escape(line)?
                            );
                        }
                        comments += "</w:comment>";
                        body += &format!(r#"<w:r><w:commentReference w:id="{i}"/></w:r>"#);
                    }
                    body += "</w:p>";
                }
                let section = inline::section(
                    &mut w,
                    p,
                    i,
                    root["layout"].as_f64().unwrap_or_default() as usize,
                    &mut links,
                )?;
                if i == pages.len() {
                    body += &section;
                } else {
                    body += &format!("<w:p><w:pPr>{section}</w:pPr></w:p>");
                }
            }
            1 => {
                let layout = root["layout"].as_f64().unwrap_or(2.) as usize;
                let (name, background, boxes) = slides::content(p, layout)?;
                notes(&mut w, i, p["notes"].as_str().unwrap_or(""))?;
                let images = slide_media(
                    &mut w,
                    i,
                    p,
                    &mut media,
                    root["layout"].as_f64().unwrap_or(2.) as usize,
                )?;
                let path = format!("slides/slide{i}.xml");
                links += &link(i, "slide", &path);
                body += &format!(r#"<p:sldId id="{}" r:id="rId{i}"/>"#, 255 + i);
                w.part(&format!("ppt/{path}"),"presentationml.slide",&format!(r#"<p:sld xmlns:p="{NS}/presentationml/2006/main" xmlns:a="{NS}/drawingml/2006/main"><p:cSld name="{name}">{background}<p:spTree><p:nvGrpSpPr><p:cNvPr id="1" name=""/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>{boxes}{images}</p:spTree></p:cSld></p:sld>"#))?;
            }
            3 => {
                let name = if raw.is_empty() {
                    format!("Sheet{i}")
                } else {
                    raw.into()
                };
                if name.encode_utf16().count() > 31
                    || name.contains(['[', ']', '*', '?', ':', '/', '\\', '\n', '\t'])
                    || name.starts_with('\'')
                    || name.ends_with('\'')
                    || !names.insert(name.to_lowercase())
                {
                    return Err("Use unique valid sheet titles up to 31 characters".into());
                }
                chart::write(&mut w, i, &name, p)?;
                let path = format!("worksheets/sheet{i}.xml");
                links += &link(i, "worksheet", &path);
                body += &format!(
                    r#"<sheet name="{}" sheetId="{i}" r:id="rId{i}"/>"#,
                    escape(&name)?
                );
                w.part(
                    &format!("xl/{path}"),
                    "spreadsheetml.worksheet",
                    &sheet(p, &sheet_names)?,
                )?;
            }
            _ => return Err("Unsupported project type".into()),
        }
    }
    let (path, ty, data) = match kind {
        0 => (
            "word/document.xml",
            "wordprocessingml.document.main",
            format!(
                r#"<w:document xmlns:wp="{NS}/drawingml/2006/wordprocessingDrawing" xmlns:a="{NS}/drawingml/2006/main" xmlns:pic="{NS}/drawingml/2006/picture" xmlns:r="{REL}" xmlns:w="{NS}/wordprocessingml/2006/main"><w:body>{body}</w:body></w:document>"#
            ),
        ),
        1 => {
            let (w_pt, h_pt) = slides::size(root["layout"].as_f64().unwrap_or(2.) as usize)?;
            let (cx, cy) = (w_pt * 12700, h_pt * 12700);
            w.links("ppt/_rels/presentation.xml.rels", &links)?;
            (
                "ppt/presentation.xml",
                "presentationml.presentation.main",
                format!(
                    r#"<p:presentation xmlns:p="{NS}/presentationml/2006/main" xmlns:r="{REL}"><p:sldIdLst>{body}</p:sldIdLst><p:sldSz cx="{cx}" cy="{cy}"/><p:notesSz cx="6858000" cy="9144000"/></p:presentation>"#
                ),
            )
        }
        _ => {
            let epoch = |p: &Value| match p.get("date1904") {
                None => Some(0),
                Some(v) => v.as_u64().filter(|n| *n <= 1),
            };
            let date1904 = epoch(&pages[0]).ok_or("Invalid date system")?;
            if pages.iter().any(|p| epoch(p) != Some(date1904)) {
                return Err("Inconsistent workbook date systems".into());
            }
            links += &link(pages.len() + 1, "styles", "styles.xml");
            w.part(
                "xl/styles.xml",
                "spreadsheetml.styles",
                &sheet_styles::write(),
            )?;
            w.links("xl/_rels/workbook.xml.rels", &links)?;
            (
                "xl/workbook.xml",
                "spreadsheetml.sheet.main",
                format!(
                    r#"<workbook xmlns="{NS}/spreadsheetml/2006/main" xmlns:r="{REL}"><workbookPr date1904="{date1904}"/><sheets>{body}</sheets></workbook>"#
                ),
            )
        }
    };
    if kind == 0 {
        if !comments.is_empty() {
            links += &format!(
                r#"<Relationship Id="comments" Type="{REL}/comments" Target="comments.xml"/>"#
            );
            w.part("word/comments.xml","wordprocessingml.comments",&format!(r#"<w:comments xmlns:w="{NS}/wordprocessingml/2006/main">{comments}</w:comments>"#))?;
        }
        w.links(
            "word/_rels/document.xml.rels",
            &(link(1, "styles", "styles.xml") + &links),
        )?;
        w.part("word/styles.xml","wordprocessingml.styles",&format!(r#"<w:styles xmlns:w="{NS}/wordprocessingml/2006/main"><w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/><w:pPr><w:outlineLvl w:val="0"/></w:pPr><w:rPr><w:b/><w:sz w:val="36"/></w:rPr></w:style><w:style w:type="paragraph" w:styleId="Heading2"><w:name w:val="heading 2"/><w:pPr><w:outlineLvl w:val="1"/></w:pPr><w:rPr><w:b/><w:sz w:val="28"/></w:rPr></w:style><w:style w:type="paragraph" w:styleId="PrismReview"><w:name w:val="PRISM page reference"/></w:style></w:styles>"#))?;
    }
    w.part(path, ty, &data)?;
    w.links("_rels/.rels", &link(1, "officeDocument", path))?;
    let types = w.types.clone() + "</Types>";
    w.part("[Content_Types].xml", "", &types)?;
    w.zip.finish()?.sync_all()?;
    Ok(())
}
