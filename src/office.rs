//! Bounded OPC reads. Parts are never extracted and links never leave the package.
use crate::Result;
use roxmltree::{Document, Node, ParsingOptions};
use serde_json::{Value, json};
use std::{
    collections::{HashMap, HashSet},
    fs::File,
    io::{Read, Write},
    path::Path,
};
use zip::ZipArchive;
struct Package {
    zip: ZipArchive<File>,
    left: u64,
    pixels_left: u64,
}
fn xml(s: &str) -> Result<Document<'_>> {
    Ok(Document::parse_with_options(
        s,
        ParsingOptions {
            nodes_limit: 150_000,
            ..Default::default()
        },
    )?)
}
fn named(n: Node, name: &str) -> bool {
    n.is_element() && n.tag_name().name() == name
}
fn text(n: Node) -> String {
    n.descendants()
        .filter(|x| named(*x, "t"))
        .filter_map(|x| x.text())
        .collect()
}
fn paragraphs(n: Node, limit: usize) -> Result<String> {
    let mut out = String::new();
    for (i, p) in n.descendants().filter(|x| named(*x, "p")).enumerate() {
        if i > 0 {
            out.push('\n')
        }
        for r in p.descendants().filter(|r| r.is_element()) {
            match r.tag_name().name() {
                "t" => out.push_str(r.text().unwrap_or("")),
                "br" => out.push('\n'),
                "tab" => out.push('\t'),
                _ => (),
            }
            if out.len() > limit {
                return Err("Text exceeds native page limit".into());
            }
        }
    }
    Ok(out)
}
type Links = HashMap<String, (String, String)>;
impl Package {
    fn part(&mut self, name: &str) -> Result<String> {
        let f = self.zip.by_name(name)?;
        let mut s = String::new();
        let max = self.left.min(8 << 20);
        if f.size() > max || f.take(max + 1).read_to_string(&mut s)? as u64 > max {
            return Err("Office decompression budget exceeded".into());
        }
        self.left -= s.len() as u64;
        Ok(s)
    }
    fn links(&mut self, part: &str) -> Result<Links> {
        let (dir, file) = part
            .rsplit_once('/')
            .map_or((String::new(), part), |(d, f)| (format!("{d}/"), f));
        let s = self.part(&format!("{dir}_rels/{file}.rels"))?;
        let mut links = Links::new();
        for r in xml(&s)?
            .root_element()
            .children()
            .filter(|n| named(*n, "Relationship"))
        {
            if r.attribute("TargetMode").unwrap_or("Internal") != "Internal" {
                continue;
            }
            let target = r.attribute("Target").ok_or("Missing target")?;
            if target.contains([':', '\\']) {
                continue;
            }
            let path = if let Some(t) = target.strip_prefix('/') {
                t.to_owned()
            } else {
                format!("{dir}{target}")
            };
            let mut pieces = vec![];
            for p in path.split('/') {
                match p {
                    "." => (),
                    ".." => {
                        pieces.pop().ok_or("Invalid package path")?;
                    }
                    "" => return Err("Empty path component".into()),
                    _ => pieces.push(p),
                }
            }
            let kind = r
                .attribute("Type")
                .unwrap_or("")
                .rsplit('/')
                .next()
                .unwrap();
            if links
                .insert(
                    r.attribute("Id").ok_or("Missing id")?.into(),
                    (kind.into(), pieces.join("/")),
                )
                .is_some()
            {
                return Err("Repeated relationship".into());
            }
        }
        Ok(links)
    }
}
fn related<'a>(links: &'a Links, kind: &str) -> Option<&'a str> {
    links.values().find(|v| v.0 == kind).map(|v| v.1.as_str())
}
fn page(body: &str) -> Value {
    json!({"body":body,"notes":"","paper":0,"font":0,"layers":[],"cells":{}})
}
fn cells(n: Node, shared: &[String]) -> Result<Value> {
    let mut out = json!({});
    for c in n.descendants().filter(|n| named(*n, "c")) {
        let addr = c.attribute("r").ok_or("Missing cell address")?;
        if !valid_address(addr) || out.get(addr).is_some() {
            return Err("Expected unique cells in A1:H20".into());
        }
        let child = |k| c.children().find(|x| named(*x, k));
        let raw = child("v").and_then(|x| x.text()).unwrap_or("");
        let value = if let Some(f) = child("f") {
            if f.attribute("t").unwrap_or("normal") != "normal" {
                return Err("Shared or array formula unsupported".into());
            }
            format!("={}", f.text().ok_or("Empty formula")?)
        } else {
            let t = match c.attribute("t").unwrap_or("n") {
                "s" => shared
                    .get(raw.parse::<usize>()?)
                    .ok_or("Missing shared string")?
                    .clone(),
                "inlineStr" => text(c),
                "b" => if raw == "1" { "TRUE" } else { "FALSE" }.into(),
                _ => raw.into(),
            };
            if t.starts_with('=') {
                return Err("Literal leading equals cannot be imported safely".into());
            }
            t
        };
        if value.len() > 1024 {
            return Err("Cell exceeds 1024 bytes".into());
        }
        out[addr] = value.into();
    }
    Ok(out)
}
fn valid_address(s: &str) -> bool {
    matches!(s.as_bytes().first(), Some(b'A'..=b'H'))
        && matches!(
            &s.as_bytes()[1..],
            [b'1'..=b'9'] | [b'1', b'0'..=b'9'] | [b'2', b'0']
        )
}
pub fn import(input: &Path, output: &Path) -> Result<()> {
    let file = File::open(input)?;
    if file.metadata()?.len() > 32 << 20 {
        return Err("32 MiB Office input limit".into());
    }
    let mut pkg = Package {
        zip: ZipArchive::new(file)?,
        left: 32 << 20,
        pixels_left: 64 << 20,
    };
    if pkg.zip.len() > 4096 {
        return Err("Too many package parts".into());
    }
    let mut seen = HashSet::new();
    for i in 0..pkg.zip.len() {
        let f = pkg.zip.by_index_raw(i)?;
        if f.name().contains(['\\', ':'])
            || f.name().split('/').any(|p| p == "..")
            || !seen.insert(f.name().to_owned())
        {
            return Err("Unsafe or repeated package path".into());
        }
    }
    let root = pkg.links("")?;
    let main = related(&root, "officeDocument").ok_or("Missing Office document")?;
    let s = pkg.part(main)?;
    let doc = xml(&s)?;
    let node = doc.root_element();
    let mut pages = vec![];
    let kind = match node.tag_name().name() {
        "document" => {
            pages = word::read(node)?;
            0
        }
        "presentation" | "workbook" => {
            let slides = named(node, "presentation");
            let links = pkg.links(main)?;
            let mut shared = vec![];
            if !slides && let Some(path) = related(&links, "sharedStrings") {
                let strings = pkg.part(path)?;
                for n in xml(&strings)?
                    .root_element()
                    .children()
                    .filter(|n| named(*n, "si"))
                {
                    shared.push(text(n))
                }
            }
            let mut budget = 24usize << 20;
            for n in node
                .descendants()
                .filter(|n| named(*n, if slides { "sldId" } else { "sheet" }))
            {
                if pages.len() >= 100 {
                    return Err("100 page limit".into());
                }
                let id = n
                    .attributes()
                    .find(|a| a.name() == "id" && a.namespace().is_some())
                    .ok_or("Missing relationship id")?
                    .value();
                let (ty, path) = links.get(id).ok_or("Missing internal relationship")?;
                if ty != if slides { "slide" } else { "worksheet" } {
                    return Err("Unsupported page type".into());
                }
                let data = pkg.part(path)?;
                let part = xml(&data)?;
                let p = if slides {
                    let mut p = page(&paragraphs(part.root_element(), 65536)?);
                    let (dir, f) = path.rsplit_once('/').unwrap_or(("", path));
                    let rels = if seen.contains(&format!("{dir}/_rels/{f}.rels")) {
                        pkg.links(path)?
                    } else {
                        Links::new()
                    };
                    p["layers"] =
                        pictures::read(&mut pkg, node, part.root_element(), &rels, budget)?;
                    if let Some(notes) = related(&rels, "notesSlide") {
                        let data = pkg.part(notes)?;
                        let notes = xml(&data)?;
                        let body = notes.descendants().find(|s| {
                            named(*s, "sp")
                                && s.descendants()
                                    .any(|x| named(x, "ph") && x.attribute("type") == Some("body"))
                        });
                        if let Some(body) = body {
                            p["notes"] = paragraphs(body, 16384)?.into()
                        }
                    }
                    p
                } else {
                    let name = n.attribute("name").ok_or("Unnamed sheet")?;
                    if name.len() > 128 {
                        return Err("Sheet name too long".into());
                    }
                    let mut p = page(name);
                    p["cells"] = cells(part.root_element(), &shared)?;
                    p
                };
                budget = budget
                    .checked_sub(serde_json::to_vec(&p)?.len())
                    .ok_or("Project too large")?;
                pages.push(p)
            }
            if slides { 1 } else { 3 }
        }
        _ => return Err("Unsupported Office document".into()),
    };
    if pages.is_empty() {
        return Err("No editable pages".into());
    }
    let project = json!({"prism":1,"kind":kind,"layout":([0,2,4,1][kind]),"pages":pages});
    File::create(output)?.write_all(&serde_json::to_vec(&project)?)?;
    Ok(())
}
mod pictures;
mod word;
mod write;
pub use write::export;
