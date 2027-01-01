//! Native slide coordinates use points. Unknown paper sizes fit the widescreen frame.
use super::write::escape;
use super::*;

const SIZES: [(i64, i64); 8] = [
    (595, 842),
    (612, 792),
    (960, 540),
    (800, 600),
    (800, 800),
    (842, 1191),
    (420, 595),
    (612, 1008),
];
pub(super) fn size(layout: usize) -> Result<(i64, i64)> {
    SIZES
        .get(layout)
        .copied()
        .ok_or_else(|| "Invalid slide size".into())
}
pub(super) fn layout(deck: Node) -> usize {
    let Some(n) = deck.children().find(|n| named(*n, "sldSz")) else {
        return 2;
    };
    let get = |k| n.attribute(k).and_then(|s| s.parse::<i64>().ok());
    SIZES
        .iter()
        .position(|(w, h)| get("cx") == Some(w * 12700) && get("cy") == Some(h * 12700))
        .unwrap_or_else(|| {
            let ratio = get("cx").unwrap_or(16) as f64 / get("cy").unwrap_or(9) as f64;
            [2, 3, 4, 0, 1, 7]
                .into_iter()
                .min_by(|&a, &b| {
                    let diff = |i: usize| (SIZES[i].0 as f64 / SIZES[i].1 as f64 - ratio).abs();
                    diff(a).total_cmp(&diff(b))
                })
                .unwrap_or(2)
        })
}

fn shape_name<'a>(n: Node<'a, '_>) -> &'a str {
    n.descendants()
        .find(|x| named(*x, "cNvPr"))
        .and_then(|x| x.attribute("name"))
        .unwrap_or("")
}
pub(super) fn body_frame(n: Node) -> bool {
    shape_name(n).starts_with("PRISM Body ")
}
pub(super) fn shape_preset(n: Node) -> Option<&'static str> {
    let prst = n
        .descendants()
        .find(|x| named(*x, "prstGeom"))
        .and_then(|x| x.attribute("prst"))?;
    Some(match prst {
        "rect" | "flowChartProcess" => "rect",
        "ellipse" | "flowChartConnector" => "ellipse",
        "roundRect" | "flowChartTerminator" | "flowChartAlternateProcess" => "roundRect",
        "triangle" => "triangle",
        "rtTriangle" => "rtTriangle",
        "diamond" | "flowChartDecision" => "diamond",
        "parallelogram" | "flowChartInputOutput" => "parallelogram",
        "trapezoid" => "trapezoid",
        "pentagon" => "pentagon",
        "hexagon" | "flowChartPreparation" => "hexagon",
        "octagon" => "octagon",
        "star5" => "star5",
        "plus" | "flowChartCross" => "plus",
        "can" | "flowChartMagneticDisk" => "can",
        "flowChartDocument" => "document",
        "rightArrow" => "rightArrow",
        "leftArrow" => "leftArrow",
        "upArrow" => "upArrow",
        "downArrow" => "downArrow",
        "chevron" => "chevron",
        "homePlate" => "homePlate",
        "line" | "straightConnector1" | "bentConnector2" | "bentConnector3" | "bentConnector4"
        | "bentConnector5" | "curvedConnector2" | "curvedConnector3" | "curvedConnector4"
        | "curvedConnector5" => "line",
        _ => return None,
    })
}
// 0 straight, 1 elbow, 2 curved. Kept separate from the visual preset name.
pub(super) fn connector_route(n: Node) -> Option<u8> {
    let prst = n
        .descendants()
        .find(|x| named(*x, "prstGeom"))
        .and_then(|x| x.attribute("prst"))?;
    Some(match prst {
        "line" | "straightConnector1" => 0,
        "bentConnector2" | "bentConnector3" | "bentConnector4" | "bentConnector5" => 1,
        "curvedConnector2" | "curvedConnector3" | "curvedConnector4" | "curvedConnector5" => 2,
        _ => return None,
    })
}
// OOXML headEnd marks the start of a line, tailEnd marks the end.
pub(super) fn arrows(n: Node) -> (bool, bool) {
    let mut start = false;
    let mut end = false;
    for x in n.descendants() {
        if named(x, "headEnd")
            && x.attribute("type")
                .is_some_and(|v| v != "none" && !v.is_empty())
        {
            start = true;
        }
        if named(x, "tailEnd")
            && x.attribute("type")
                .is_some_and(|v| v != "none" && !v.is_empty())
        {
            end = true;
        }
    }
    (start, end)
}
pub(super) fn shape_type(n: Node) -> Option<u8> {
    if !named(n, "sp") || n.descendants().any(|x| named(x, "ph")) {
        return None;
    }
    let name = shape_name(n);
    if name.starts_with("PRISM Body ") {
        return None;
    }
    let has_text = n
        .descendants()
        .any(|x| named(x, "t") && !x.text().unwrap_or("").is_empty());
    let shape = n
        .descendants()
        .find(|x| named(*x, "prstGeom"))
        .and_then(|x| x.attribute("prst"));
    if name.starts_with("PRISM Signature ") {
        Some(3)
    } else if name.starts_with("PRISM Text ")
        || (has_text
            && n.descendants()
                .any(|x| named(x, "cNvSpPr") && matches!(x.attribute("txBox"), Some("1" | "true"))))
    {
        Some(2)
    } else if has_text {
        // Known autoshapes keep their geometry and carry the label on top.
        if shape_preset(n).is_some() {
            None
        } else {
            Some(2)
        }
    } else {
        match shape {
            Some("rect") => Some(0),
            Some("ellipse") => Some(1),
            _ => None,
        }
    }
}
pub(super) fn page_data(
    slide: Node,
    layers: Value,
    excluded: &HashSet<roxmltree::NodeId>,
    mut frames: HashMap<roxmltree::NodeId, Value>,
) -> Result<Value> {
    let mut p = page("");
    if let Some(name) = slide
        .children()
        .find(|x| named(*x, "cSld"))
        .and_then(|x| x.attribute("name"))
        .and_then(|s| s.strip_prefix("PRISM v1 "))
    {
        for ((field, max), v) in [("slideLayout", 3), ("paper", 6), ("font", 2)]
            .into_iter()
            .zip(name.split(' '))
        {
            if let Ok(n) = v.parse::<u8>()
                && n <= max
            {
                p[field] = n.into();
            }
        }
    }
    let mut positioned = Vec::new();
    let mut complete = true;
    let mut row = 0;
    let mut lines = vec![];
    let mut length = 0;
    for para in slide.descendants().filter(|x| named(*x, "p")) {
        if para.ancestors().any(|x| excluded.contains(&x.id())) {
            continue;
        }
        let mut value = String::new();
        slide_text(para, &mut value, 0)?;
        if let Some(sp) = para.ancestors().find(|x| named(*x, "sp"))
            && let Some(name) = shape_name(sp).strip_prefix("PRISM Body ")
            && name.ends_with(" heading")
            && sp.descendants().find(|x| named(*x, "p")) == Some(para)
        {
            value.insert_str(0, "# ");
        }
        length += value.len() + usize::from(!lines.is_empty());
        if length > 65536 {
            return Err("Slide body exceeds native limit".into());
        }
        let count = value.split('\n').count();
        if let Some(sp) = para.ancestors().find(|x| named(*x, "sp"))
            && let Some(frame) = frames.get_mut(&sp.id())
        {
            if frame.get("first").is_none() {
                frame["first"] = row.into();
            }
            frame["last"] = (row + count).into();
        } else if !value.trim().is_empty() {
            complete = false;
        }
        row += count;
        lines.push(value);
    }
    if complete && p.get("slideLayout").is_none() {
        positioned.extend(frames.into_values().filter(|f| f.get("first").is_some()));
        positioned.sort_by_key(|v| v["first"].as_u64());
        if !positioned.is_empty() {
            p["slideFrames"] = positioned.into();
        }
    }
    if p.get("slideLayout").is_none()
        && let Some(bg) = slide_layout::background(slide)
    {
        p["slideBackground"] = bg.into();
    }
    p["body"] = lines.join("\n").into();
    p["layers"] = layers;
    Ok(p)
}

const FILLS: [&str; 7] = [
    "FFFFFF", "FBF5E9", "461F31", "18223C", "173C37", "FFFEFB", "F6F4EF",
];
const INKS: [&str; 7] = [
    "222837", "352726", "FFF5EE", "F4F6FF", "F3F7EB", "252239", "222838",
];
const TONES: [&str; 7] = [
    "355899", "914638", "FFBEA0", "9BBAFF", "B4EBBF", "376F81", "80416A",
];
fn index(p: &Value, key: &str, max: usize) -> Result<usize> {
    match p.get(key) {
        None => Ok(0),
        Some(v) => v
            .as_f64()
            .filter(|n| n.fract() == 0. && *n >= 0. && *n <= max as f64)
            .map(|v| v as usize)
            .ok_or_else(|| format!("Invalid {key}").into()),
    }
}
fn rgb<'a>(value: &'a Value, key: &str) -> Option<&'a str> {
    value
        .get(key)?
        .as_str()?
        .strip_prefix('#')
        .filter(|s| s.len() == 6 && s.bytes().all(|b| b.is_ascii_hexdigit()))
}
fn fill(color: &str) -> String {
    format!(r#"<a:solidFill><a:srgbClr val="{color}"/></a:solidFill>"#)
}
fn transform([x, y, w, h]: [f64; 4]) -> String {
    let [x, y, w, h] = [x, y, w, h].map(|v| (v * 12700.).round() as i64);
    format!(r#"<a:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{w}" cy="{h}"/></a:xfrm>"#)
}
// PRISM-only metadata travels in the standard shape description field, so
// external viewers show the object and the round trip keeps named groups and
// equation markers. Format: PRISM group:NAME | equation
pub(super) fn meta_attr(l: &Value) -> Result<String> {
    let group = l["group"].as_str().filter(|s| !s.is_empty());
    let equation = l["equation"].as_f64() == Some(1.);
    match (group, equation) {
        (Some(g), _) if g.len() > 512 => Err("Invalid group name".into()),
        (Some(g), true) => Ok(format!(" descr=\"PRISM group:{} | equation\"", escape(g)?)),
        (Some(g), false) => Ok(format!(" descr=\"PRISM group:{}\"", escape(g)?)),
        (None, true) => Ok(" descr=\"PRISM equation\"".to_owned()),
        (None, false) => Ok(String::new()),
    }
}
pub(super) fn shape_meta<'a>(n: Node<'a, '_>) -> (Option<&'a str>, bool) {
    let Some(meta) = n
        .descendants()
        .find(|x| named(*x, "cNvPr"))
        .and_then(|x| x.attribute("descr"))
        .and_then(|d| d.strip_prefix("PRISM "))
    else {
        return (None, false);
    };
    if let Some(rest) = meta.strip_prefix("group:") {
        if let Some(group) = rest.strip_suffix(" | equation") {
            return (
                (!group.is_empty() && group.len() <= 512).then_some(group),
                true,
            );
        }
        return (
            (!rest.is_empty() && rest.len() <= 512).then_some(rest),
            false,
        );
    }
    (None, meta == "equation")
}
struct TextBox<'a> {
    id: usize,
    name: &'a str,
    rect: [f64; 4],
    size: f64,
    bold: bool,
    italic: bool,
    align: usize,
    ink: Option<&'a str>,
    background: Option<&'a str>,
    group: String,
    text: &'a str,
}
impl TextBox<'_> {
    fn xml(&self, p: &Value) -> Result<String> {
        let Self {
            id,
            name,
            rect,
            size,
            bold,
            italic,
            align,
            ink,
            background,
            group,
            text,
        } = self;
        let face = ["Sans", "Serif", "Monospace"][index(p, "font", 2)?];
        let ink = fill(ink.unwrap_or(INKS[index(p, "paper", 6)?]));
        let sz = (size * 100.).round().clamp(100., 400000.) as i64;
        let align = ["l", "ctr", "r"][(*align).min(2)];
        let xfrm = transform(*rect);
        let mut paragraphs = String::new();
        for line in text.split('\n') {
            let line = escape(line)?;
            let b = u8::from(*bold);
            let i = u8::from(*italic);
            paragraphs += &format!(
                r#"<a:p><a:pPr algn="{align}"/><a:r><a:rPr sz="{sz}" b="{b}" i="{i}">{ink}<a:latin typeface="{face}"/></a:rPr><a:t>{line}</a:t></a:r></a:p>"#
            )
        }
        let background = match background {
            Some(color) => fill(color),
            None => "<a:noFill/>".to_owned(),
        };
        Ok(format!(
            r#"<p:sp><p:nvSpPr><p:cNvPr id="{id}" name="{name}"{group}/><p:cNvSpPr txBox="1"/><p:nvPr/></p:nvSpPr><p:spPr>{xfrm}<a:prstGeom prst="rect"><a:avLst/></a:prstGeom>{background}<a:ln><a:noFill/></a:ln></p:spPr><p:txBody><a:bodyPr lIns="0" rIns="0" tIns="0" bIns="0"><a:normAutofit/></a:bodyPr><a:lstStyle/>{paragraphs}</p:txBody></p:sp>"#
        ))
    }
}

pub(super) fn oriented(xml: String, layer: &Value) -> Result<String> {
    let bitmap = layer["type"].as_f64() == Some(4.);
    let angle = layer[if bitmap { "frameRotation" } else { "rotation" }]
        .as_f64()
        .unwrap_or_default();
    if !(0.0..=360.).contains(&angle) {
        return Err("Invalid object rotation".into());
    }
    let rot = (angle * 60000.).round() as i64;
    let h = index(layer, "flipH", 1)?;
    let v = index(layer, "flipV", 1)?;
    let mut out = xml;
    if rot != 0 || h != 0 || v != 0 {
        if !out.contains("<a:xfrm>") {
            return Err("Transformed tables and charts require PDF or PRISM export".into());
        }
        out = out.replacen(
            "<a:xfrm>",
            &format!(r#"<a:xfrm rot="{rot}" flipH="{h}" flipV="{v}">"#),
            1,
        );
    }
    if !bitmap && let Some(alpha) = layer["opacity"].as_f64().filter(|a| *a < 1.) {
        if !out.contains("<a:srgbClr ") || out.contains("<p:graphicFrame>") {
            return Err("Transparent object requires PDF or PRISM export".into());
        }
        let amt = (alpha.clamp(0., 1.) * 100000.).round() as u32;
        out = out.replace(
            "\"/></a:solidFill>",
            &format!(r#""><a:alpha val="{amt}"/></a:srgbClr></a:solidFill>"#),
        );
    }
    Ok(out)
}

pub(super) fn object(l: &Value, p: &Value, id: usize) -> Result<String> {
    let kind = index(l, "type", 6)?;
    let coord = |k: &str, min: f64, max: f64| {
        l[k].as_f64()
            .filter(|v| (min..=max).contains(v))
            .ok_or("Invalid slide object geometry")
    };
    let rect = [
        coord("x", -1200., 1200.)?,
        coord("y", -1200., 1200.)?,
        coord("w", 1., 1600.)?,
        coord("h", 1., 1600.)?,
    ];
    if kind == 5 || kind == 6 {
        let xfrm = transform(rect);
        let width =
            (l["strokeWidth"].as_f64().unwrap_or(1.).clamp(0.1, 64.) * 12700.).round() as i64;
        let stroke = fill(rgb(l, "stroke").unwrap_or("4B5563"));
        let group = meta_attr(l)?;
        if kind == 5 {
            let route =
                ["straightConnector1", "bentConnector2", "curvedConnector3"][index(l, "route", 2)?];
            let head = ["none", "triangle"][index(l, "arrowStart", 1)?];
            let tail = ["none", "triangle"][index(l, "arrow", 1)?];
            return Ok(format!(
                r#"<p:cxnSp><p:nvCxnSpPr><p:cNvPr id="{id}" name="Connector {id}"{group}/><p:cNvCxnSpPr/><p:nvPr/></p:nvCxnSpPr><p:spPr>{xfrm}<a:prstGeom prst="{route}"><a:avLst/></a:prstGeom><a:ln w="{width}">{stroke}<a:headEnd type="{head}"/><a:tailEnd type="{tail}"/></a:ln></p:spPr></p:cxnSp>"#
            ));
        }
        let shape = match l["shape"].as_str().unwrap_or("") {
            "document" => "flowChartDocument",
            s @ ("roundRect" | "rect" | "ellipse" | "triangle" | "rtTriangle" | "diamond"
            | "parallelogram" | "trapezoid" | "pentagon" | "hexagon" | "octagon" | "star5"
            | "plus" | "can" | "rightArrow" | "leftArrow" | "upArrow" | "downArrow"
            | "chevron" | "homePlate") => s,
            _ => return Err("Unknown shape".into()),
        };
        let bg = fill(rgb(l, "fill").unwrap_or(TONES[index(p, "paper", 6)?]));
        let line = if rgb(l, "stroke").is_some() {
            format!(r#"<a:ln w="{width}">{stroke}</a:ln>"#)
        } else {
            "<a:ln><a:noFill/></a:ln>".into()
        };
        let mut paragraphs = String::new();
        let ink = fill(rgb(l, "ink").unwrap_or(INKS[index(p, "paper", 6)?]));
        let align = ["l", "ctr", "r"][index(l, "align", 2)?];
        let sz = (l["size"].as_f64().unwrap_or(16.).clamp(4., 180.) * 100.).round() as i64;
        let bold = index(l, "bold", 1)?;
        let italic = index(l, "italic", 1)?;
        for text in l["text"]
            .as_str()
            .filter(|s| s.len() <= 4096)
            .ok_or("Invalid shape text")?
            .split('\n')
        {
            paragraphs += &format!(
                r#"<a:p><a:pPr algn="{align}"/><a:r><a:rPr sz="{sz}" b="{bold}" i="{italic}">{ink}</a:rPr><a:t>{}</a:t></a:r></a:p>"#,
                escape(text)?
            );
        }
        return Ok(format!(
            r#"<p:sp><p:nvSpPr><p:cNvPr id="{id}" name="Shape {id}"{group}/><p:cNvSpPr/><p:nvPr/></p:nvSpPr><p:spPr>{xfrm}<a:prstGeom prst="{shape}"><a:avLst/></a:prstGeom>{bg}{line}</p:spPr><p:txBody><a:bodyPr/><a:lstStyle/>{paragraphs}</p:txBody></p:sp>"#
        ));
    }
    if kind == 2 && l.get("tableCols").is_some() {
        return slide_table::write(l, rect, id);
    }
    if kind >= 2 {
        let label = if kind == 2 { "Text" } else { "Signature" };
        let text = l["text"]
            .as_str()
            .filter(|s| s.len() <= 4096)
            .ok_or("Invalid label")?;
        let size = match l["size"].as_f64() {
            Some(v) if v.is_finite() => v.clamp(4., 180.),
            _ if kind == 2 => (rect[3] * 0.62).min(80.),
            _ => (rect[3] * 0.59).min(70.),
        };
        let bold = match l["bold"] {
            Value::Null => kind == 2,
            _ => index(l, "bold", 1)? == 1,
        };
        let italic = index(l, "italic", 1)? == 1;
        let align = index(l, "align", 2)?;
        return TextBox {
            id,
            name: &format!("PRISM {label} {id}"),
            rect,
            size,
            bold,
            italic,
            align,
            ink: rgb(l, "ink"),
            background: rgb(l, "fill"),
            group: meta_attr(l)?,
            text,
        }
        .xml(p);
    }
    let shape = if kind == 0 { "rect" } else { "ellipse" };
    let xfrm = transform(rect);
    let fill = fill(rgb(l, "fill").unwrap_or(TONES[index(p, "paper", 6)?]));
    let group = meta_attr(l)?;
    Ok(format!(
        r#"<p:sp><p:nvSpPr><p:cNvPr id="{id}" name="PRISM {shape} {id}"{group}/><p:cNvSpPr/><p:nvPr/></p:nvSpPr><p:spPr>{xfrm}<a:prstGeom prst="{shape}"><a:avLst/></a:prstGeom>{fill}<a:ln><a:noFill/></a:ln></p:spPr></p:sp>"#
    ))
}
pub(super) fn content(p: &Value, layout: usize) -> Result<(String, String, String)> {
    let paper = index(p, "paper", 6)?;
    let font = index(p, "font", 2)?;
    let mode = index(p, "slideLayout", 3)?;
    let (w, h) = size(layout)?;
    let (w, h) = (w as f64, h as f64);
    let raw = p["body"].as_str().ok_or("Expected body")?;
    let mut boxes = String::new();
    let mut add = |id, text: &str, rect: [f64; 4], size, bold, centered| -> Result<()> {
        let (text, tag) = if let Some(s) = text.strip_prefix("# ") {
            (s, " heading")
        } else {
            (text, "")
        };
        let name = format!("PRISM Body {id}{tag}");
        boxes += &TextBox {
            id,
            name: &name,
            rect: [rect[0] * w, rect[1] * h, rect[2] * w, rect[3] * h],
            size,
            bold,
            italic: false,
            align: usize::from(centered),
            ink: None,
            background: None,
            group: String::new(),
            text,
        }
        .xml(p)?;
        Ok(())
    };
    let body_size = (h * 0.0389).clamp(12., 40.);
    if mode == 0 {
        add(2, raw, [0.05, 0.08, 0.90, 0.84], body_size, false, false)?;
    } else {
        let mut parts = raw.splitn(2, '\n');
        let title = parts.next().unwrap_or("");
        let (a, b) = match mode {
            1 => ([0.08, 0.30, 0.84, 0.22], [0.12, 0.55, 0.76, 0.33]),
            2 => ([0.07, 0.08, 0.86, 0.20], [0.07, 0.31, 0.86, 0.60]),
            _ => ([0.06, 0.16, 0.38, 0.68], [0.52, 0.16, 0.42, 0.68]),
        };
        add(2, title, a, (w.min(h) * 0.083).min(96.), true, mode == 1)?;
        if let Some(body) = parts.next() {
            add(3, body, b, body_size, false, mode == 1)?;
        }
    }
    Ok((
        format!("PRISM v1 {mode} {paper} {font}"),
        format!(
            "<p:bg><p:bgPr>{}<a:effectLst/></p:bgPr></p:bg>",
            fill(rgb(p, "slideBackground").unwrap_or(FILLS[paper]))
        ),
        boxes,
    ))
}

pub(super) fn paragraph_text(node: Node, limit: usize) -> Result<String> {
    let mut out = String::new();
    for (i, p) in node.descendants().filter(|x| named(*x, "p")).enumerate() {
        if i > 0 {
            out.push('\n');
        }
        slide_text(p, &mut out, 0)?;
        if out.len() > limit {
            return Err("Text exceeds native page limit".into());
        }
    }
    Ok(out)
}

// Linear notation keeps numerator, denominator and script boundaries intact
// in editable text. The sandboxed preview handles typeset Office Math.
fn slide_text(node: Node, out: &mut String, depth: usize) -> Result<()> {
    if depth > 64 || out.len() > 65536 {
        return Err("Slide paragraph exceeds native limit".into());
    }
    let tag = node.tag_name().name();
    let child = |key: &str| node.children().find(|x| named(*x, key));
    match tag {
        "nary" => {
            let chr = node
                .children()
                .find(|x| named(*x, "naryPr"))
                .and_then(|p| p.attribute("chr"))
                .map(|c| match c {
                    "∫" => "∫",
                    "∏" => "∏",
                    "∮" => "∮",
                    "⋃" => "⋃",
                    "⋂" => "⋂",
                    _ => "∑",
                })
                .unwrap_or("∑");
            out.push_str(chr);
            for (key, mark) in [("sub", "_("), ("sup", "^(")] {
                if let Some(c) = child(key) {
                    out.push_str(mark);
                    for g in c.children().filter(Node::is_element) {
                        slide_text(g, out, depth + 1)?;
                    }
                    out.push(')');
                }
            }
            if let Some(e) = child("e") {
                out.push_str(" (");
                slide_text(e, out, depth + 1)?;
                out.push(')');
            }
            return Ok(());
        }
        "d" => {
            let prst = child("dPr");
            let beg = prst.and_then(|p| p.attribute("begChr")).unwrap_or("(");
            let end = prst.and_then(|p| p.attribute("endChr")).unwrap_or(")");
            out.push_str(beg);
            for c in node.children().filter(Node::is_element) {
                if named(c, "e") {
                    slide_text(c, out, depth + 1)?;
                }
            }
            out.push_str(end);
            return Ok(());
        }
        "func" => {
            if let Some(name) = child("fName") {
                slide_text(name, out, depth + 1)?;
            }
            if let Some(e) = child("e") {
                out.push('(');
                slide_text(e, out, depth + 1)?;
                out.push(')');
            }
            return Ok(());
        }
        "acc" => {
            if let Some(chr) = child("accPr").and_then(|p| p.attribute("chr")) {
                out.push_str(chr);
            }
            if let Some(e) = child("e") {
                out.push('(');
                slide_text(e, out, depth + 1)?;
                out.push(')');
            }
            return Ok(());
        }
        "bar" => out.push('‾'),
        "limLow" | "limUpp" => {
            if let Some(e) = child("e") {
                slide_text(e, out, depth + 1)?;
            }
            if let Some(lim) = child("lim") {
                out.push_str(if tag == "limLow" { "_(" } else { "^(" });
                slide_text(lim, out, depth + 1)?;
                out.push(')');
            }
            return Ok(());
        }
        "eqArr" => {
            let mut first = true;
            for c in node.children().filter(Node::is_element) {
                if named(c, "e") {
                    if !first {
                        out.push_str(" ; ");
                    }
                    first = false;
                    slide_text(c, out, depth + 1)?;
                }
            }
            return Ok(());
        }
        // The DrawingML math wrapper a14:m shares the local name "m"; only the
        // OMML matrix record has direct mr rows.
        "m" if node.children().any(|c| named(c, "mr")) => {
            let mut first = true;
            for row in node.children().filter(|c| named(*c, "mr")) {
                if !first {
                    out.push_str(" ; ");
                }
                first = false;
                let mut cell = true;
                for c in row.children().filter(|c| named(*c, "e")) {
                    if !cell {
                        out.push_str(", ");
                    }
                    cell = false;
                    slide_text(c, out, depth + 1)?;
                }
            }
            return Ok(());
        }
        _ => {}
    }
    let (open, close) = match tag {
        "t" => (node.text().unwrap_or(""), ""),
        "br" => ("\n", ""),
        "tab" => ("\t", ""),
        "num" => ("(", ")"),
        "den" => ("/(", ")"),
        "sup" => ("^(", ")"),
        "sub" => ("_(", ")"),
        "rad" => ("√(", ")"),
        "deg" | "rPr" | "pPr" | "dPr" | "accPr" | "naryPr" => return Ok(()),
        _ => ("", ""),
    };
    out.push_str(open);
    for child in node.children().filter(Node::is_element) {
        slide_text(child, out, depth + 1)?;
    }
    out.push_str(close);
    Ok(())
}
