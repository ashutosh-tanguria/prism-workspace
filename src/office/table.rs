//! Simple rectangular tables have one editable pipe-delimited row per line.
use super::*;

pub(super) fn read(table: Node, body: &mut String) -> Result<()> {
    if table.descendants().skip(1).any(|n| {
        matches!(
            n.tag_name().name(),
            "tbl"
                | "gridSpan"
                | "vMerge"
                | "hMerge"
                | "drawing"
                | "pict"
                | "object"
                | "br"
                | "fldChar"
                | "oMath"
        )
    }) {
        return Err("Nested, merged or rich table needs compatibility preview".into());
    }
    let mut columns = None;
    for (i, row) in table.children().filter(|n| named(*n, "tr")).enumerate() {
        if i > 0 {
            body.push('\n')
        }
        body.push('|');
        let mut count = 0;
        for cell in row.children().filter(|n| named(*n, "tc")) {
            let value = paragraphs(cell, 4096)?;
            if value.contains(['|', '\n']) || value.contains("[[image:") {
                return Err("Unsupported multi-paragraph or delimited table cell".into());
            }
            body.push_str(&value);
            body.push('|');
            count += 1;
            if body.len() > 65536 {
                return Err("Document table exceeds page budget".into());
            }
        }
        if !(1..=12).contains(&count) || columns.replace(count).is_some_and(|old| old != count) {
            return Err("Expected rectangular table with at most 12 columns".into());
        }
    }
    Ok(())
}

pub(super) fn cells(line: &str) -> Option<Vec<&str>> {
    let row = line.strip_prefix('|')?.strip_suffix('|')?;
    let cells: Vec<_> = row.split('|').collect();
    (cells.len() <= 12 && !row.contains("[[image:")).then_some(cells)
}
pub(super) fn start(count: usize) -> String {
    let mut out =
        String::from(r#"<w:tbl><w:tblPr><w:tblW w:w="5000" w:type="pct"/><w:tblBorders>"#);
    for edge in ["top", "left", "bottom", "right", "insideH", "insideV"] {
        out += &format!(r#"<w:{edge} w:val="single" w:sz="6" w:color="8294AB"/>"#);
    }
    out += "</w:tblBorders></w:tblPr><w:tblGrid>";
    for _ in 0..count {
        out += &format!(r#"<w:gridCol w:w="{}"/>"#, 9000 / count)
    }
    out + "</w:tblGrid>"
}
pub(super) fn row(cells: &[&str]) -> String {
    let mut out = String::from("<w:tr>");
    for cell in cells {
        out += &format!(
            r#"<w:tc><w:tcPr><w:tcW w:w="{}" w:type="pct"/></w:tcPr><w:p><w:r><w:t xml:space="preserve">{cell}</w:t></w:r></w:p></w:tc>"#,
            5000 / cells.len()
        );
    }
    out + "</w:tr>"
}
