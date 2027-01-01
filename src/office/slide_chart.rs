use super::*;
use write::{NS, PackageWriter, REL, escape, link};

fn number(text: &str) -> Result<f64> {
    text.trim()
        .parse::<f64>()
        .ok()
        .filter(|n| n.abs() <= 1e100)
        .ok_or_else(|| "Invalid chart number".into())
}

fn series_points<'a>(ser: Node<'a, '_>, key: &str) -> Result<Vec<&'a str>> {
    let group = ser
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
    let (node, chart_kind) = if let Some(b) = doc.descendants().find(|n| named(*n, "barChart")) {
        let dir = b
            .children()
            .find(|n| named(*n, "barDir"))
            .and_then(|n| n.attribute("val"));
        (b, if dir == Some("bar") { 1 } else { 0 })
    } else if let Some(l) = doc.descendants().find(|n| named(*n, "lineChart")) {
        (l, 2)
    } else if let Some(p) = doc.descendants().find(|n| named(*n, "pieChart")) {
        (p, 3)
    } else {
        return Ok(false);
    };
    let series: Vec<_> = node
        .children()
        .filter(|n| named(*n, "ser"))
        .take(6)
        .collect();
    if series.is_empty() {
        return Ok(false);
    }
    let labels = series_points(series[0], "cat")?;
    if labels.is_empty() {
        return Ok(false);
    }
    let mut columns = Vec::with_capacity(series.len());
    for ser in &series {
        let vals = series_points(*ser, "val")?;
        if vals.len() != labels.len() {
            return Ok(false);
        }
        for v in &vals {
            number(v)?;
        }
        columns.push(vals);
    }
    let mut rows = Vec::with_capacity(labels.len());
    for (i, label) in labels.into_iter().enumerate() {
        let mut line = String::from(label);
        for col in &columns {
            line.push('\t');
            line.push_str(col[i]);
        }
        rows.push(line);
    }
    let text = rows.join("\n");
    if text.len() > 4096 {
        return Err("Slide chart exceeds 4 KiB".into());
    }
    layer["text"] = text.into();
    layer["type"] = 2.into();
    layer["barChart"] = 1.into();
    layer["chartKind"] = chart_kind.into();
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
    let lines: Vec<&str> = text.lines().collect();
    let n = lines.len();
    if !(1..=64).contains(&n) {
        return Err("Expected 1–64 rows".into());
    }
    let chart_kind = l["chartKind"].as_i64().unwrap_or(0).clamp(0, 3);
    let mut labels = String::new();
    let mut series_cols: Vec<Vec<f64>> = Vec::new();
    for (i, row) in lines.iter().enumerate() {
        let parts: Vec<&str> = row.split('\t').collect();
        if parts.len() < 2 || parts.len() > 7 || parts[0].is_empty() {
            return Err("Expected label and 1–6 numeric columns separated by Tab".into());
        }
        let s_count = parts.len() - 1;
        if i == 0 {
            series_cols = vec![Vec::with_capacity(n); s_count];
        } else if s_count != series_cols.len() {
            return Err("Inconsistent chart series count".into());
        }
        labels += &format!(r#"<c:pt idx="{i}"><c:v>{}</c:v></c:pt>"#, escape(parts[0])?);
        for (s, raw) in parts[1..].iter().enumerate() {
            series_cols[s].push(number(raw)?);
        }
    }
    let mut series_xml = String::new();
    let max_series = if chart_kind == 3 {
        1
    } else {
        series_cols.len()
    };
    for (s, vals) in series_cols.iter().take(max_series).enumerate() {
        let mut pts = String::new();
        for (i, v) in vals.iter().enumerate() {
            pts += &format!(r#"<c:pt idx="{i}"><c:v>{v}</c:v></c:pt>"#);
        }
        series_xml += &format!(
            r#"<c:ser><c:idx val="{s}"/><c:order val="{s}"/><c:cat><c:strLit><c:ptCount val="{n}"/>{labels}</c:strLit></c:cat><c:val><c:numLit><c:ptCount val="{n}"/>{pts}</c:numLit></c:val></c:ser>"#
        );
    }
    let plot = match chart_kind {
        2 => format!(
            r#"<c:lineChart><c:grouping val="standard"/>{series_xml}<c:axId val="1"/><c:axId val="2"/></c:lineChart>
<c:catAx><c:axId val="1"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="b"/><c:crossAx val="2"/></c:catAx>
<c:valAx><c:axId val="2"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="l"/><c:crossAx val="1"/></c:valAx>"#
        ),
        3 => format!(r#"<c:pieChart><c:varyColors val="1"/>{series_xml}</c:pieChart>"#),
        k => {
            let dir = if k == 1 { "bar" } else { "col" };
            format!(
                r#"<c:barChart><c:barDir val="{dir}"/><c:grouping val="clustered"/>{series_xml}<c:axId val="1"/><c:axId val="2"/></c:barChart>
<c:catAx><c:axId val="1"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="b"/><c:crossAx val="2"/></c:catAx>
<c:valAx><c:axId val="2"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="l"/><c:crossAx val="1"/></c:valAx>"#
            )
        }
    };
    let chart = format!(
        r#"<c:chartSpace xmlns:c="{NS}/drawingml/2006/chart"><c:chart><c:plotArea><c:layout/>{plot}</c:plotArea></c:chart></c:chartSpace>"#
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
