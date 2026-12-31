use super::*;
use write::{NS, REL, PackageWriter, escape, link};

fn number(text: &str) -> Result<f64> {
    text.trim()
        .parse::<f64>()
        .ok()
        .filter(|n| n.abs() <= 1e100)
        .ok_or_else(|| "Invalid chart number".into())
}

pub(super) fn read(
    pkg: &mut Package,
    rels: &Links,
    frame: Node,
    layer: &mut Value,
) -> Result<bool> {
    let Some(id) = frame
        .descendants()
        .find(|n| named(*n, "chart"))
        .and_then(|n| n.attributes().find(|a| a.name() == "id"))
    else {
        return Ok(false);
    };
    let (_, path) = rels
        .get(id.value())
        .filter(|(kind, _)| kind == "chart")
        .ok_or("Invalid chart relationship")?;
    let source = pkg.part(path)?;
    let doc = xml(&source)?;
    let Some(bars) = doc.descendants().find(|n| named(*n, "barChart")) else {
        return Ok(false);
    };
    if !bars
        .children()
        .any(|n| named(n, "barDir") && n.attribute("val") == Some("col"))
        || doc.descendants().filter(|n| named(*n, "ser")).count() != 1
    {
        return Ok(false);
    }
    let points = |key: &str| -> Result<Vec<&str>> {
        let group = bars
            .descendants()
            .find(|n| named(*n, key))
            .ok_or("Missing series")?;
        let mut data = Vec::new();
        for pt in group.descendants().filter(|n| named(*n, "pt")) {
            if data.len() >= 64
                || pt.attribute("idx").and_then(|s| s.parse::<usize>().ok()) != Some(data.len())
            {
                return Err("Unsupported chart point".into());
            }
            let value = pt
                .children()
                .find(|n| named(*n, "v"))
                .and_then(|n| n.text())
                .ok_or("Missing point value")?;
            if value.contains(['\t', '\n', '\r']) {
                return Err("Unsupported chart label".into());
            }
            data.push(value);
        }
        Ok(data)
    };
    let labels = points("cat")?;
    let values = points("val")?;
    if labels.is_empty() || labels.len() != values.len() {
        return Ok(false);
    }
    let mut rows = Vec::new();
    for (label, value) in labels.into_iter().zip(values) {
        number(value)?;
        rows.push(format!("{label}\t{value}"));
    }
    let text = rows.join("\n");
    if text.len() > 4096 {
        return Err("Slide chart exceeds 4 KiB".into());
    }
    layer["text"] = text.into();
    layer["type"] = 2.into();
    layer["barChart"] = 1.into();
    layer["align"] = 1.into();
    layer["ink"] = "#15253E".into();
    Ok(true)
}
pub(super) fn write(
    w: &mut PackageWriter,
    l: &Value,
    slide: usize,
    j: usize,
    rels: &mut String,
) -> Result<String> {
    let coord = |key: &str, min: f64, max: f64| -> Result<i64> {
        let n = l[key]
            .as_f64()
            .filter(|n| (min..=max).contains(n))
            .ok_or("Bad chart geometry")?;
        Ok((n * 12700.).round() as i64)
    };
    let (x, y, cx, cy) = (
        coord("x", -1200., 1200.)?,
        coord("y", -1200., 1200.)?,
        coord("w", 1., 1600.)?,
        coord("h", 1., 1600.)?,
    );
    let text = l["text"]
        .as_str()
        .filter(|s| s.len() <= 4096)
        .ok_or("Invalid chart")?;
    let n = text.lines().count();
    if !(1..=64).contains(&n) {
        return Err("Expected 1–64 rows".into());
    }
    let mut labels = String::new();
    let mut values = String::new();
    for (i, row) in text.lines().enumerate() {
        let (label, value) = row
            .split_once('\t')
            .filter(|(k, _)| !k.is_empty())
            .ok_or("Missing chart label or value")?;
        labels += &format!(r#"<c:pt idx="{i}"><c:v>{}</c:v></c:pt>"#, escape(label)?);
        values += &format!(r#"<c:pt idx="{i}"><c:v>{}</c:v></c:pt>"#, number(value)?);
    }
    let chart = format!(
        r#"<c:chartSpace xmlns:c="{NS}/drawingml/2006/chart"><c:chart><c:plotArea><c:layout/>
<c:barChart><c:barDir val="col"/><c:grouping val="clustered"/><c:ser><c:idx val="0"/><c:order val="0"/>
<c:cat><c:strLit><c:ptCount val="{n}"/>{labels}</c:strLit></c:cat>
<c:val><c:numLit><c:ptCount val="{n}"/>{values}</c:numLit></c:val></c:ser>
<c:axId val="1"/><c:axId val="2"/></c:barChart>
<c:catAx><c:axId val="1"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="b"/><c:crossAx val="2"/></c:catAx>
<c:valAx><c:axId val="2"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="l"/><c:crossAx val="1"/></c:valAx>
</c:plotArea></c:chart></c:chartSpace>"#
    );
    let name = format!("charts/chart{slide}_{j}.xml");
    w.part(&format!("ppt/{name}"), "drawingml.chart", &chart)?;
    let rid = j + 2;
    *rels += &link(rid, "chart", &format!("../{name}"));
    let id = j + 4;
    let group = slides::meta_attr(l)?;
    Ok(format!(
        r#"<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id="{id}" name="Chart {id}"{group}/><p:cNvGraphicFramePr/><p:nvPr/></p:nvGraphicFramePr><p:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{cx}" cy="{cy}"/></p:xfrm><a:graphic><a:graphicData uri="{NS}/drawingml/2006/chart"><c:chart xmlns:r="{REL}" xmlns:c="{NS}/drawingml/2006/chart" r:id="rId{rid}"/></a:graphicData></a:graphic></p:graphicFrame>"#
    ))
}
