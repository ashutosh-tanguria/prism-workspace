//! Up to six linked column/line series per worksheet. Its ranges are the source of truth.
use super::write::{NS, PackageWriter, REL, escape, link};
use super::{Package, Result, Value, grid, json, named, related, xml};

fn range(expr: &str, sheet: &str) -> Result<(usize, usize, usize)> {
    let (owner, cells) = expr.rsplit_once('!').ok_or("Expected a worksheet range")?;
    let quoted = format!("'{}'", sheet.replace('\'', "''"));
    if owner != sheet && owner != quoted {
        return Err("External chart series require preview".into());
    }
    let (first, last) = cells.split_once(':').unwrap_or((cells, cells));
    let coord = |s: &str| grid::coordinates(&s.replace('$', "")).ok_or("Invalid chart range");
    let (y, x) = coord(first)?;
    let (end, col) = coord(last)?;
    if x != col || end < y || end - y >= 256 {
        return Err("Unsupported chart range".into());
    }
    Ok((x - 1, y - 1, end - y + 1))
}

pub(super) fn read(pkg: &mut Package, sheet: &str, p: &mut Value) -> Result<()> {
    let links = pkg.links(sheet)?;
    let drawing = related(&links, "drawing").ok_or("Missing worksheet drawing")?;
    let content = pkg.part(drawing)?;
    let drawing_xml = xml(&content)?;
    let mut objects = drawing_xml.descendants().filter(|n| {
        n.is_element() && matches!(n.tag_name().name(), "chart" | "pic" | "sp" | "cxnSp")
    });
    let element = objects
        .next()
        .filter(|n| named(*n, "chart"))
        .ok_or("Unsupported sheet drawing")?;
    if objects.next().is_some() {
        return Err("Multiple drawings require compatibility preview".into());
    }
    let rid = element
        .attributes()
        .find(|a| a.name() == "id")
        .ok_or("Missing chart relationship")?
        .value();
    let rels = pkg.links(drawing)?;
    let (_, path) = rels
        .get(rid)
        .filter(|(kind, _)| kind == "chart")
        .ok_or("Invalid chart relationship")?;
    let chart = pkg.part(path)?;
    let doc = xml(&chart)?;
    let mut series = doc.descendants().filter(|n| named(*n, "ser"));
    let item = series.next().ok_or("Missing chart series")?;
    let parent = item.parent_element().ok_or("Invalid chart")?;
    let plot = match parent.tag_name().name() {
        "pieChart" => 1,
        "doughnutChart" => 2,
        "barChart"
            if parent
                .children()
                .any(|n| named(n, "barDir") && n.attribute("val") == Some("bar")) =>
        {
            3
        }
        "barChart" | "lineChart" => 0,
        _ => return Err("Unsupported chart series".into()),
    };
    let source = |item: roxmltree::Node, tag: &str| -> Result<_> {
        let expr = item
            .children()
            .find(|n| named(*n, tag))
            .and_then(|n| n.descendants().find(|e| named(*e, "f")))
            .and_then(|n| n.text())
            .ok_or("Missing chart range")?;
        range(expr, p["body"].as_str().unwrap_or_default())
    };
    let (col, row, count) = source(item, "cat")?;
    let mut width = 0;
    for data in std::iter::once(item).chain(series) {
        width += 1;
        if width > 6
            || data.parent_element() != Some(parent)
            || source(data, "cat")? != (col, row, count)
            || source(data, "val")? != (col + width, row, count)
        {
            return Err("Use shared labels and up to six adjacent value columns".into());
        }
    }
    if matches!(plot, 1 | 2) && width != 1 {
        return Err("Multi-ring charts require compatibility preview".into());
    }
    p["chart"] = json!({"series":width,"col":col,"row":row,"count":count,"line":u8::from(named(parent,"lineChart"))});
    if plot != 0 {
        p["chart"]["plot"] = plot.into();
    }
    Ok(())
}

pub(super) fn write(w: &mut PackageWriter, i: usize, name: &str, p: &Value) -> Result<()> {
    let Some(c) = p.get("chart") else {
        return Ok(());
    };
    let get = |key: &str, max: usize| {
        c[key]
            .as_u64()
            .filter(|v| *v < max as u64)
            .map(|v| v as usize)
            .ok_or("Invalid chart")
    };
    let col = get("col", grid::COLS - 1)?;
    let row = get("row", grid::ROWS)?;
    let count = get("count", 257)?;
    if count == 0 || row + count > grid::ROWS {
        return Err("Invalid chart row count".into());
    }
    let line = get("line", 2)? == 1;
    let title = escape(&name.replace('\'', "''"))?;
    let reference = |x| {
        let a = grid::address(x, 0);
        let label = a.trim_end_matches('1');
        format!("'{title}'!${label}${}:${label}${}", row + 1, row + count)
    };
    let width = if c.get("series").is_some() {
        get("series", 7)?
    } else {
        1
    };
    if width == 0 || col + width >= grid::COLS {
        return Err("Invalid series width".into());
    }
    let plot = if c.get("plot").is_some() {
        get("plot", 4)?
    } else {
        0
    };
    let circular = matches!(plot, 1 | 2);
    if (circular && width != 1) || (plot != 0 && line) {
        return Err("Invalid chart type and series count".into());
    }
    let categories = reference(col);
    let mut data = String::new();
    for j in 0..width {
        let values = reference(col + j + 1);
        let label = grid::address(col + j + 1, 0);
        let label = label.trim_end_matches('1');
        data += &format!(
            r#"<c:ser><c:idx val="{j}"/><c:order val="{j}"/><c:tx><c:v>{label}</c:v></c:tx><c:cat><c:strRef><c:f>{categories}</c:f></c:strRef></c:cat><c:val><c:numRef><c:f>{values}</c:f></c:numRef></c:val></c:ser>"#
        );
    }
    let legend = if width > 1 || circular {
        r#"<c:legend><c:legendPos val="r"/></c:legend>"#
    } else {
        ""
    };
    let (kind, settings) = match plot {
        1 => ("pieChart", r#"<c:varyColors val="1"/>"#),
        2 => ("doughnutChart", r#"<c:varyColors val="1"/>"#),
        3 => (
            "barChart",
            r#"<c:barDir val="bar"/><c:grouping val="clustered"/>"#,
        ),
        _ if line => ("lineChart", r#"<c:grouping val="standard"/>"#),
        _ => (
            "barChart",
            r#"<c:barDir val="col"/><c:grouping val="clustered"/>"#,
        ),
    };
    let end = match plot {
        1 => "",
        2 => r#"<c:holeSize val="57"/>"#,
        _ => r#"<c:axId val="1"/><c:axId val="2"/>"#,
    };
    let (cat, val) = if plot == 3 { ("l", "b") } else { ("b", "l") };
    let axes = if circular {
        String::new()
    } else {
        format!(
            r#"<c:catAx><c:axId val="1"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="{cat}"/><c:crossAx val="2"/></c:catAx>
<c:valAx><c:axId val="2"/><c:scaling><c:orientation val="minMax"/></c:scaling><c:axPos val="{val}"/><c:crossAx val="1"/></c:valAx>"#
        )
    };
    let chart = format!(
        r#"<c:chartSpace xmlns:c="{NS}/drawingml/2006/chart"><c:chart><c:plotArea><c:layout/>
<c:{kind}>{settings}{data}{end}</c:{kind}>{axes}</c:plotArea>{legend}<c:plotVisOnly val="1"/></c:chart></c:chartSpace>"#
    );
    let drawing = format!(
        r#"<xdr:wsDr xmlns:xdr="{NS}/drawingml/2006/spreadsheetDrawing" xmlns:a="{NS}/drawingml/2006/main" xmlns:r="{REL}" xmlns:c="{NS}/drawingml/2006/chart"><xdr:oneCellAnchor>
<xdr:from><xdr:col>3</xdr:col><xdr:colOff>0</xdr:colOff><xdr:row>1</xdr:row><xdr:rowOff>0</xdr:rowOff></xdr:from>
<xdr:ext cx="5400000" cy="3200000"/><xdr:graphicFrame macro=""><xdr:nvGraphicFramePr><xdr:cNvPr id="1" name="Chart"/><xdr:cNvGraphicFramePr/></xdr:nvGraphicFramePr>
<xdr:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/></xdr:xfrm><a:graphic><a:graphicData uri="{NS}/drawingml/2006/chart"><c:chart r:id="rId1"/></a:graphicData></a:graphic></xdr:graphicFrame><xdr:clientData/></xdr:oneCellAnchor></xdr:wsDr>"#
    );
    w.part(
        &format!("xl/charts/chart{i}.xml"),
        "drawingml.chart",
        &chart,
    )?;
    w.part(&format!("xl/drawings/drawing{i}.xml"), "drawing", &drawing)?;
    w.links(
        &format!("xl/worksheets/_rels/sheet{i}.xml.rels"),
        &link(1, "drawing", &format!("../drawings/drawing{i}.xml")),
    )?;
    w.links(
        &format!("xl/drawings/_rels/drawing{i}.xml.rels"),
        &link(1, "chart", &format!("../charts/chart{i}.xml")),
    )
}
