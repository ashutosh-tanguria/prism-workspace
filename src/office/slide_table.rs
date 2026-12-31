//! Preserve rectangular DrawingML tables as one moveable layer. A matrix uses
//! tabs and newlines so edits never retain hidden, stale cell values.
use super::*;
use write::escape;

pub(super) fn read(frame: Node, layer: &mut Value) -> Result<bool> {
    let Some(tbl) = frame.descendants().find(|n| named(*n, "tbl")) else {
        return Ok(false);
    };
    let dimension = |n: Node, k: &str| n.attribute(k)?.parse::<u32>().ok().filter(|v| *v > 0);
    let Some(cols) = tbl
        .descendants()
        .filter(|n| named(*n, "gridCol"))
        .map(|n| dimension(n, "w"))
        .collect::<Option<Vec<_>>>()
    else {
        return Ok(false);
    };
    if !(1..=24).contains(&cols.len()) {
        return Ok(false);
    }
    let mut rows = vec![];
    let mut matrix = vec![];
    let mut size = 0;
    for row in tbl.children().filter(|n| named(*n, "tr")) {
        if rows.len() >= 64 {
            return Ok(false);
        }
        let Some(h) = dimension(row, "h") else {
            return Ok(false);
        };
        rows.push(h);
        let mut values = vec![];
        for cell in row.children().filter(|n| named(*n, "tc")) {
            if ["hMerge", "vMerge", "gridSpan", "rowSpan"]
                .into_iter()
                .any(|k| cell.attribute(k).is_some())
            {
                return Ok(false);
            }
            let value = paragraphs(cell, 65536)?.replace(['\n', '\t', '\r'], " ");
            size += value.len() + 1;
            if size > 4097 {
                return Ok(false);
            }
            values.push(value);
        }
        if values.len() != cols.len() {
            return Ok(false);
        }
        matrix.push(values.join("\t"));
    }
    if rows.is_empty() {
        return Ok(false);
    }
    layer["ink"] = "#15253E".into();
    layer["type"] = 2.into();
    layer["text"] = matrix.join("\n").into();
    layer["tableCols"] = cols.into();
    layer["tableRows"] = rows.into();
    layer["headerRow"] = u8::from(
        tbl.children()
            .any(|n| named(n, "tblPr") && matches!(n.attribute("firstRow"), Some("1" | "true"))),
    )
    .into();
    Ok(true)
}
fn sizes(values: &Value, extent: i64, limit: usize) -> Result<Vec<i64>> {
    let list = values
        .as_array()
        .filter(|v| !v.is_empty() && v.len() <= limit)
        .ok_or("Bad table dimensions")?;
    let weights = list
        .iter()
        .map(|v| {
            v.as_f64()
                .filter(|n| (1.0..=4294967295.).contains(n))
                .ok_or("Invalid table size")
        })
        .collect::<std::result::Result<Vec<_>, _>>()?;
    let sum = weights.iter().sum::<f64>();
    Ok(weights
        .iter()
        .map(|v| ((v / sum * extent as f64).round() as i64).max(1))
        .collect())
}
pub(super) fn write(layer: &Value, rect: [f64; 4], id: usize) -> Result<String> {
    let [x, y, w, h] = rect.map(|n| (n * 12700.).round() as i64);
    let widths = sizes(&layer["tableCols"], w, 24)?;
    let heights = sizes(&layer["tableRows"], h, 64)?;
    let header = u8::from(layer["headerRow"].as_f64() == Some(1.));
    let group = slides::meta_attr(layer)?;
    let mut xml = format!(
        r#"<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id="{id}" name="Table {id}"{group}/><p:cNvGraphicFramePr/><p:nvPr/></p:nvGraphicFramePr><p:xfrm><a:off x="{x}" y="{y}"/><a:ext cx="{w}" cy="{h}"/></p:xfrm><a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/table"><a:tbl><a:tblPr firstRow="{header}" bandRow="1"/><a:tblGrid>"#
    );
    for width in &widths {
        xml += &format!(r#"<a:gridCol w="{width}"/>"#);
    }
    xml += "</a:tblGrid>";
    let mut rows = layer["text"]
        .as_str()
        .filter(|s| s.len() <= 4096)
        .ok_or("Bad table text")?
        .split('\n');
    for height in heights {
        let mut row = rows.next().ok_or("Missing table row")?.split('\t');
        xml += &format!(r#"<a:tr h="{height}">"#);
        for _ in &widths {
            let value = escape(row.next().ok_or("Missing table column")?)?;
            xml += &format!(
                "<a:tc><a:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:t>{value}</a:t></a:r></a:p></a:txBody><a:tcPr/></a:tc>"
            );
        }
        if row.next().is_some() {
            return Err("Too many table columns".into());
        }
        xml += "</a:tr>";
    }
    if rows.next().is_some() {
        return Err("Too many table rows".into());
    }
    xml += "</a:tbl></a:graphicData></a:graphic></p:graphicFrame>";
    Ok(xml)
}
