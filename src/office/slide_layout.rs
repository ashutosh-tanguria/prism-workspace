//! Resolve internal layout/master placeholders once per deck. All geometry stays in
//! the source EMU coordinate space until the slide's actual dimensions are known.
use super::*;

#[derive(Default)]
pub(super) struct Templates {
    layouts: HashMap<String, HashMap<u32, Placeholder>>,
    masters: HashMap<String, HashMap<String, [f64; 4]>>,
    master_backgrounds: HashMap<String, String>,
    backgrounds: HashMap<String, String>,
}
struct Placeholder {
    kind: String,
    rect: [f64; 4],
}
fn child<'a, 'b>(n: Node<'a, 'b>, key: &str) -> Option<Node<'a, 'b>> {
    n.children().find(|x| named(*x, key))
}
fn pair(n: Node, key: &str, a: &str, b: &str) -> Option<(f64, f64)> {
    let c = child(n, key)?;
    let get = |k| c.attribute(k)?.parse::<i64>().ok().map(|i| i as f64);
    Some((get(a)?, get(b)?))
}
fn raw_rect(xfrm: Node) -> Option<[f64; 4]> {
    let (x, y) = pair(xfrm, "off", "x", "y")?;
    let (w, h) = pair(xfrm, "ext", "cx", "cy")?;
    Some([x, y, w, h])
}
fn transform(n: Node) -> Option<[f64; 4]> {
    let mut rect = raw_rect(n.descendants().find(|x| named(*x, "xfrm"))?)?;
    for group in n.ancestors().filter(|x| named(*x, "grpSp")).take(17) {
        let t = child(child(group, "grpSpPr")?, "xfrm")?;
        let [x, y, w, h] = raw_rect(t)?;
        let (cx, cy) = pair(t, "chOff", "x", "y")?;
        let (cw, ch) = pair(t, "chExt", "cx", "cy")?;
        if cw <= 0. || ch <= 0. {
            return None;
        }
        rect = [
            x + (rect[0] - cx) * w / cw,
            y + (rect[1] - cy) * h / ch,
            rect[2] * w / cw,
            rect[3] * h / ch,
        ];
    }
    Some(rect)
}
fn ph<'a>(n: Node<'a, '_>) -> Option<(u32, &'a str)> {
    let p = n.descendants().find(|x| named(*x, "ph"))?;
    Some((
        p.attribute("idx").unwrap_or("0").parse().ok()?,
        p.attribute("type").unwrap_or("obj"),
    ))
}
fn master_kind(kind: &str) -> &str {
    match kind {
        "ctrTitle" => "title",
        "obj" | "subTitle" | "chart" | "tbl" | "pic" => "body",
        _ => kind,
    }
}
impl Templates {
    pub(super) fn load(&mut self, pkg: &mut Package, rels: &Links) -> Result<()> {
        let Some(path) = related(rels, "slideLayout") else {
            return Ok(());
        };
        if self.layouts.contains_key(path) {
            return Ok(());
        }
        let (dir, file) = path.rsplit_once('/').unwrap_or(("", path));
        let mut master = None;
        let mut master_path = None;
        if pkg
            .zip
            .index_for_name(&format!("{dir}/_rels/{file}.rels"))
            .is_some()
        {
            let links = pkg.links(path)?;
            if let Some(m) = related(&links, "slideMaster") {
                master_path = Some(m.to_owned());
                if !self.masters.contains_key(m) {
                    let data = pkg.part(m)?;
                    let xml = xml(&data)?;
                    let mut boxes = HashMap::new();
                    for sp in xml.descendants().filter(|x| named(*x, "sp")).take(256) {
                        if let (Some((_, kind)), Some(rect)) = (ph(sp), transform(sp)) {
                            boxes.insert(kind.to_owned(), rect);
                        }
                    }
                    if let Some(bg) = background(xml.root_element()) {
                        self.master_backgrounds.insert(m.to_owned(), bg);
                    }
                    self.masters.insert(m.to_owned(), boxes);
                }
                master = self.masters.get(m);
            }
        }
        let data = pkg.part(path)?;
        let xml = xml(&data)?;
        let mut boxes = HashMap::new();
        for sp in xml.descendants().filter(|x| named(*x, "sp")).take(256) {
            if let Some((idx, kind)) = ph(sp)
                && let Some(rect) =
                    transform(sp).or_else(|| master?.get(master_kind(kind)).copied())
            {
                boxes.insert(
                    idx,
                    Placeholder {
                        kind: kind.to_owned(),
                        rect,
                    },
                );
            }
        }
        if let Some(bg) = background(xml.root_element())
            .or_else(|| master_path.and_then(|m| self.master_backgrounds.get(&m).cloned()))
        {
            self.backgrounds.insert(path.to_owned(), bg);
        }
        self.layouts.insert(path.to_owned(), boxes);
        Ok(())
    }
    pub(super) fn background(&self, rels: &Links) -> Option<String> {
        self.backgrounds.get(related(rels, "slideLayout")?).cloned()
    }
    pub(super) fn frame(&self, rels: &Links, sp: Node, sx: f64, sy: f64) -> Option<Value> {
        let placeholder = ph(sp);
        let inherited = placeholder
            .and_then(|(idx, _)| self.layouts.get(related(rels, "slideLayout")?)?.get(&idx));
        let kind = inherited
            .map(|p| p.kind.as_str())
            .or_else(|| placeholder.map(|(_, k)| k))
            .unwrap_or("");
        let [x, y, w, h] = transform(sp).or_else(|| inherited.map(|p| p.rect))?;
        let (x, y, w, h) = (x * sx, y * sy, w * sx, h * sy);
        if x.abs() > 1200.
            || y.abs() > 1200.
            || !(1.0..=1600.).contains(&w)
            || !(1.0..=1600.).contains(&h)
        {
            return None;
        }
        let mut frame = json!({"x":x,"y":y,"w":w,"h":h});
        if let Some(t) = sp.descendants().find(|n| named(*n, "xfrm")) {
            for key in ["flipH", "flipV"] {
                if matches!(t.attribute(key), Some("1" | "true")) {
                    frame[key] = 1.into();
                }
            }
            if let Some(rot) = t.attribute("rot").and_then(|s| s.parse::<i32>().ok()) {
                let key = if named(sp, "pic") {
                    "frameRotation"
                } else {
                    "rotation"
                };
                frame[key] = ((rot as f64 / 60000.).rem_euclid(360.)).into();
            }
        }
        if !named(sp, "pic")
            && let Some(amt) = sp
                .descendants()
                .find(|n| named(*n, "alpha"))
                .and_then(|n| n.attribute("val"))
                .and_then(|v| v.parse::<u32>().ok())
            && (5000..100000).contains(&amt)
        {
            frame["opacity"] = (amt as f64 / 100000.).into();
        }
        if named(sp, "sp") {
            let title = matches!(kind, "title" | "ctrTitle");
            let mut size = if title {
                32.
            } else if matches!(kind, "body" | "obj" | "subTitle") {
                21.
            } else {
                18.
            };
            let mut bold = title;
            let mut alignment = if matches!(kind, "ctrTitle" | "subTitle") {
                1
            } else {
                0
            };
            if let Some(r) = sp
                .descendants()
                .find(|x| named(*x, "rPr") || named(*x, "defRPr"))
            {
                if let Some(v) = r.attribute("sz").and_then(|v| v.parse::<u32>().ok()) {
                    size = v as f64 / 100.;
                }
                if let Some(v) = r.attribute("b") {
                    bold = matches!(v, "1" | "true");
                }
                if let Some(v) = r.attribute("i") {
                    frame["italic"] = u8::from(matches!(v, "1" | "true")).into();
                }
                if let Some(color) = solid(r) {
                    frame["ink"] = color.into();
                }
            }
            if let Some(a) = sp
                .descendants()
                .find(|x| named(*x, "pPr"))
                .and_then(|p| p.attribute("algn"))
            {
                alignment = match a {
                    "ctr" => 1,
                    "r" => 2,
                    _ => 0,
                };
            }
            if let Some(color) = child(sp, "spPr").and_then(solid) {
                frame["fill"] = color.into();
            }
            frame["size"] = (size * sy * 12700.).clamp(4., 180.).into();
            frame["bold"] = u8::from(bold).into();
            frame["align"] = alignment.into();
        }
        Some(frame)
    }
}
fn solid(n: Node) -> Option<String> {
    let rgb = child(child(n, "solidFill")?, "srgbClr")?.attribute("val")?;
    (rgb.len() == 6 && rgb.bytes().all(|v| v.is_ascii_hexdigit())).then(|| format!("#{rgb}"))
}
pub(super) fn background(slide: Node) -> Option<String> {
    solid(child(child(child(slide, "cSld")?, "bg")?, "bgPr")?)
}
