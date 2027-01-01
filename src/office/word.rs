//! The Create body has two heading levels and one inline style per text span.
use super::*;

fn attr<'a>(n: Node<'a, '_>, key: &str) -> Option<&'a str> {
    n.attributes().find(|a| a.name() == key).map(|a| a.value())
}
fn enabled(n: Node, name: &str) -> bool {
    n.children()
        .any(|x| named(x, name) && !matches!(attr(x, "val"), Some("0" | "false" | "off" | "none")))
}
fn push(pages: &mut Vec<Value>, body: &mut String, layers: &mut Vec<Value>) -> Result<()> {
    if pages.len() >= 100 || body.len() > 65536 {
        return Err("Document exceeds 100 pages or 64 KiB per page".into());
    }
    let mut p = page(body);
    p["layers"] = Value::Array(std::mem::take(layers));
    pages.push(p);
    body.clear();
    Ok(())
}
pub(super) fn read(doc: Node, pkg: &mut Package, links: &Links) -> Result<Vec<Value>> {
    let mut layers = Vec::new();
    let mut budget = 24usize << 20;
    let mut pages = Vec::new();
    let mut body = String::new();
    let mut newline = false;
    let mut comments = HashMap::new();
    if let Some(path) = related(links, "comments") {
        let raw = pkg.part(path)?;
        for c in xml(&raw)?
            .root_element()
            .children()
            .filter(|c| named(*c, "comment"))
        {
            let lines = c
                .children()
                .filter(|p| named(*p, "p"))
                .map(|p| {
                    p.descendants()
                        .filter(|t| named(*t, "t"))
                        .filter_map(|t| t.text())
                        .collect::<String>()
                })
                .collect::<Vec<_>>()
                .join("\n");
            comments.insert(attr(c, "id").unwrap_or("").to_owned(), lines);
        }
    }
    let mut reviews: HashMap<usize, (String, String)> = HashMap::new();
    let mut section = Section::default();
    let mut first = 0;
    let layout = layout(doc);
    for p in doc
        .descendants()
        .filter(|n| named(*n, "p") || named(*n, "tbl"))
    {
        if p.ancestors().skip(1).any(|n| named(n, "tbl")) {
            continue;
        }
        if named(p, "tbl") {
            if newline {
                body.push('\n');
            }
            table::read(p, &mut body)?;
            newline = true;
            continue;
        }
        let props = p.children().find(|n| named(*n, "pPr"));
        if props.is_some_and(|n| enabled(n, "pageBreakBefore")) && newline {
            push(&mut pages, &mut body, &mut layers)?;
            newline = false
        }
        let review = props.is_some_and(|n| {
            n.children()
                .any(|v| named(v, "pStyle") && attr(v, "val") == Some("PrismReview"))
        });
        for reference in p.descendants().filter(|n| named(*n, "commentReference")) {
            if let Some(text) = attr(reference, "id").and_then(|id| comments.get(id)) {
                let notes = &mut reviews.entry(pages.len()).or_default().0;
                if !notes.is_empty() {
                    notes.push('\n');
                }
                if notes.len() + text.len() > 16384 {
                    return Err("Page comments exceed 16 KiB".into());
                }
                notes.push_str(text);
            }
        }
        if review {
            let text = p
                .descendants()
                .filter(|n| named(*n, "t"))
                .filter_map(|n| n.text())
                .collect::<String>();
            let url = &mut reviews.entry(pages.len()).or_default().1;
            if text.is_empty() {
                continue;
            }
            if url.is_empty() && text.starts_with("https://") && text.len() <= 2048 {
                *url = text;
                continue;
            }
        }
        let boundary = props.and_then(|n| n.children().find(|n| named(*n, "sectPr")));
        if let Some(node) = boundary
            && !p.descendants().any(|n| named(n, "r"))
        {
            push(&mut pages, &mut body, &mut layers)?;
            section.apply(node, pkg, links, &mut pages[first..], layout)?;
            first = pages.len();
            newline = false;
            continue;
        }
        let start = body.len();
        if newline {
            body.push('\n')
        }
        newline = true;
        let jc = props
            .and_then(|n| n.children().find(|x| named(*x, "jc")))
            .and_then(|n| attr(n, "val"));
        match jc {
            Some("center") => body.push_str("^c "),
            Some("right" | "end") => body.push_str("^r "),
            Some("both" | "distribute") => body.push_str("^j "),
            _ => (),
        }
        let heading = props
            .and_then(|n| n.children().find(|x| named(*x, "pStyle")))
            .and_then(|n| attr(n, "val"));
        match heading {
            Some("Heading1" | "Title") => body.push_str("# "),
            Some("Heading2") => body.push_str("## "),
            _ => (),
        }
        for run in p.descendants().filter(|n| named(*n, "r")) {
            if run.ancestors().find(|n| named(*n, "p")) != Some(p) {
                continue;
            }
            let properties = run.children().find(|n| named(*n, "rPr"));
            let styles: Vec<_> = [("b", "**"), ("i", "//"), ("u", "__"), ("strike", "~~")]
                .into_iter()
                .filter(|(key, _)| properties.is_some_and(|n| enabled(n, key)))
                .map(|(_, code)| code)
                .collect();
            for item in run.children().filter(|n| n.is_element()) {
                match item.tag_name().name() {
                    "t" => {
                        let value = item.text().unwrap_or("");
                        if !value.is_empty() {
                            for code in &styles {
                                body += code;
                            }
                            body += value;
                            for code in styles.iter().rev() {
                                body += code;
                            }
                            newline = true
                        }
                    }
                    "drawing" => {
                        if layers.len() >= 64 {
                            return Err("Too many document pictures".into());
                        }
                        let inline = item
                            .children()
                            .find(|n| named(*n, "inline"))
                            .ok_or("Floating drawing needs compatibility preview")?;
                        let extent = inline
                            .children()
                            .find(|n| named(*n, "extent"))
                            .ok_or("Missing inline extent")?;
                        let id = inline
                            .descendants()
                            .find(|n| named(*n, "blip"))
                            .and_then(|n| attr(n, "embed"))
                            .ok_or("Unsupported drawing or linked picture")?;
                        let (_, path) = links
                            .get(id)
                            .filter(|(ty, _)| ty == "image")
                            .ok_or("Missing embedded picture")?;
                        let mut layer = pictures::decode(pkg, path, &mut budget)?;
                        for (key, name) in [("w", "cx"), ("h", "cy")] {
                            let points = extent
                                .attribute(name)
                                .ok_or("Missing dimension")?
                                .parse::<u64>()? as f64
                                / 12700.;
                            if !(1.0..=1600.).contains(&points) {
                                return Err("Unsupported inline picture dimensions".into());
                            }
                            layer[key] = points.into();
                        }
                        let anchor = layers.len() + 1;
                        layer["inline"] = anchor.into();
                        layers.push(layer);
                        body += &format!("[[image:{anchor}]]");
                        newline = true;
                    }
                    "pict" | "object" => {
                        return Err("Legacy drawing needs compatibility preview".into());
                    }
                    "tab" => body.push('\t'),
                    "br" if attr(item, "type") == Some("page") => {
                        if body.len() == start + 1 && body.ends_with('\n') {
                            body.pop();
                        }
                        push(&mut pages, &mut body, &mut layers)?;
                        newline = false
                    }
                    "br" | "cr" => body.push('\n'),
                    _ => (),
                }
                if body.len() > 65536 {
                    return Err("Text exceeds native page limit".into());
                }
            }
        }
        if let Some(node) = boundary {
            push(&mut pages, &mut body, &mut layers)?;
            section.apply(node, pkg, links, &mut pages[first..], layout)?;
            first = pages.len();
            newline = false;
        }
    }
    push(&mut pages, &mut body, &mut layers)?;
    if let Some(node) = doc
        .descendants()
        .find(|n| named(*n, "sectPr") && n.parent().is_some_and(|p| named(p, "body")))
    {
        section.apply(node, pkg, links, &mut pages[first..], layout)?;
    }
    for (index, (comment, url)) in reviews {
        let p = pages.get_mut(index).ok_or("Missing comment page")?;
        p["notes"] = comment.into();
        p["sourceUrl"] = url.into();
    }
    Ok(pages)
}
pub(super) fn paragraph(line: &str) -> String {
    let (align, line) = if let Some(t) = line.strip_prefix("^c ") {
        ("center", t)
    } else if let Some(t) = line.strip_prefix("^r ") {
        ("right", t)
    } else if let Some(t) = line.strip_prefix("^j ") {
        ("both", t)
    } else if let Some(t) = line.strip_prefix("^l ") {
        ("", t)
    } else {
        ("", line)
    };
    let (heading, rest) = if let Some(t) = line.strip_prefix("# ") {
        ("Heading1", t)
    } else if let Some(t) = line.strip_prefix("## ") {
        ("Heading2", t)
    } else {
        ("", line)
    };
    let mut out = String::from("<w:p>");
    if !heading.is_empty() || !align.is_empty() {
        out += "<w:pPr>";
        if !heading.is_empty() {
            out += &format!(r#"<w:pStyle w:val="{heading}"/>"#);
        }
        if !align.is_empty() {
            out += &format!(r#"<w:jc w:val="{align}"/>"#);
        }
        out += "</w:pPr>";
    }
    styled_runs(rest, 0, &mut out);
    out + "</w:p>"
}

fn styled_runs(mut rest: &str, active: u8, out: &mut String) {
    const STYLES: [(&str, &str); 4] = [
        ("**", "<w:b/>"),
        ("//", "<w:i/>"),
        ("__", r#"<w:u w:val="single"/>"#),
        ("~~", "<w:strike/>"),
    ];
    let emit = |out: &mut String, value: &str| {
        if value.is_empty() {
            return;
        }
        out.push_str("<w:r>");
        if active != 0 {
            out.push_str("<w:rPr>");
            for (index, (_, tag)) in STYLES.iter().enumerate() {
                if active & (1 << index) != 0 {
                    out.push_str(tag);
                }
            }
            out.push_str("</w:rPr>");
        }
        out.push_str(r#"<w:t xml:space="preserve">"#);
        out.push_str(value);
        out.push_str("</w:t></w:r>");
    };
    let mut start = rest;
    while !rest.is_empty() {
        let mut matched = false;
        for (index, (token, _)) in STYLES.iter().enumerate() {
            if active & (1 << index) == 0
                && let Some(after) = rest.strip_prefix(token)
                && let Some((value, tail)) = after.split_once(token)
            {
                emit(out, &start[..start.len() - rest.len()]);
                styled_runs(value, active | (1 << index), out);
                rest = tail;
                start = tail;
                matched = true;
                break;
            }
        }
        if !matched {
            rest = &rest[rest.chars().next().unwrap().len_utf8()..];
        }
    }
    emit(out, start);
}

pub(super) fn layout(doc: Node) -> usize {
    let Some(size) = doc.descendants().find(|n| named(*n, "pgSz")) else {
        return 0;
    };
    let dim = |key| {
        attr(size, key)
            .and_then(|v| v.parse::<i64>().ok())
            .unwrap_or_default()
    };
    (0..8)
        .find(|i| {
            let (w, h) = slides::size(*i).unwrap();
            dim("w").abs_diff(w * 20) <= 20 && dim("h").abs_diff(h * 20) <= 20
        })
        .unwrap_or_default()
}

#[derive(Default)]
struct Section {
    header: String,
    footer: String,
}
impl Section {
    fn apply(
        &mut self,
        node: Node,
        pkg: &mut Package,
        links: &Links,
        pages: &mut [Value],
        layout: usize,
    ) -> Result<()> {
        for (kind, dest) in [("header", &mut self.header), ("footer", &mut self.footer)] {
            let tag = format!("{kind}Reference");
            if let Some(reference) = node
                .children()
                .find(|n| named(*n, &tag) && attr(*n, "type") == Some("default"))
            {
                let (_, path) = attr(reference, "id")
                    .and_then(|id| links.get(id))
                    .filter(|(ty, _)| ty == kind)
                    .ok_or("Missing header or footer")?;
                let raw = pkg.part(path)?;
                let doc = xml(&raw)?;
                if doc
                    .descendants()
                    .any(|n| named(n, "drawing") || named(n, "tbl"))
                {
                    return Err("Complex header or footer needs compatibility preview".into());
                }
                *dest = paragraphs(doc.root_element(), 512)?.replace('\n', " ");
                if dest.chars().count() > 80 {
                    return Err("Header or footer exceeds 80 characters".into());
                }
            }
        }
        let (w, h) = slides::size(layout)?;
        let margin = node
            .children()
            .find(|n| named(*n, "pgMar"))
            .and_then(|n| attr(n, "left"))
            .and_then(|n| n.parse::<u32>().ok())
            .map(|m| {
                [0.085, 0.055, 0.125]
                    .iter()
                    .enumerate()
                    .min_by_key(|(_, r)| {
                        ((m as f64 - w.min(h) as f64 * 20. * **r).abs() * 100.) as u64
                    })
                    .unwrap()
                    .0
            })
            .unwrap_or_default();
        for p in pages {
            p["header"] = self.header.clone().into();
            p["footer"] = self.footer.clone().into();
            p["margin"] = margin.into();
            if let Some(size) = node.children().find(|n| named(*n, "pgSz")) {
                let dim = |key| {
                    attr(size, key)?
                        .parse::<u32>()
                        .ok()
                        .filter(|v| (3600..=32000).contains(v))
                        .map(|v| (v + 10) / 20)
                };
                if let (Some(width), Some(height)) = (dim("w"), dim("h")) {
                    p["pageWidth"] = width.into();
                    p["pageHeight"] = height.into();
                    if let Some(m) = node.children().find(|n| named(*n, "pgMar")) {
                        let read = |key| attr(m, key)?.parse::<u32>().ok();
                        if let Some(t) = read("top")
                            && ["bottom", "left", "right"]
                                .iter()
                                .all(|k| read(k) == Some(t))
                            && t <= width.min(height) * 10 - 1440
                        {
                            p["inset"] = (t as f64 / 20.).into();
                        }
                    }
                }
            }
        }
        Ok(())
    }
}
