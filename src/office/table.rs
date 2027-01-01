//! Simple rectangular tables have one editable pipe-delimited row per line.
use super::*;

pub(super) fn read(table: Node, body: &mut String) -> Result<()> {
    if table.descendants().skip(1).any(|n| {
        matches!(
            n.tag_name().name(),
            "tbl" | "drawing" | "pict" | "object" | "fldChar" | "oMath"
        )
    }) {
        return Err("Nested or embedded-object table needs compatibility preview".into());
    }
    let mut rows_out: Vec<Vec<String>> = Vec::new();
    let mut max_cols = 0usize;
    for row in table.children().filter(|n| named(*n, "tr")) {
        let mut cells = Vec::new();
        for cell in row.children().filter(|n| named(*n, "tc")) {
            let value = paragraphs(cell, 4096)?
                .replace(['\n', '\r'], " ")
                .replace('|', "/")
                .replace("[[image:", "[image:");
            let span = cell
                .children()
                .find(|n| named(*n, "tcPr"))
                .and_then(|p| p.children().find(|n| named(*n, "gridSpan")))
                .and_then(|g| g.attributes().find(|a| a.name() == "val"))
                .and_then(|a| a.value().parse::<usize>().ok())
                .unwrap_or(1)
                .clamp(1, 12);
            cells.push(value);
            for _ in 1..span {
                cells.push(String::new());
            }
            if cells.len() > 12 {
                return Err("Table exceeds 12 columns".into());
            }
        }
        if cells.is_empty() {
            continue;
        }
        max_cols = max_cols.max(cells.len());
        rows_out.push(cells);
    }
    for (i, mut row) in rows_out.into_iter().enumerate() {
        row.resize(max_cols, String::new());
        if i > 0 {
            body.push('\n');
        }
        body.push('|');
        for cell in row {
            body.push_str(&cell);
            body.push('|');
        }
        if body.len() > 65536 {
            return Err("Document table exceeds page budget".into());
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
pub(super) fn row_styled(cells: &[&str], header: bool) -> String {
    let mut out = String::from("<w:tr>");
    let shade = if header {
        r#"<w:shd w:val="clear" w:color="auto" w:fill="E8EEF5"/>"#
    } else {
        ""
    };
    let rpr = if header { "<w:rPr><w:b/></w:rPr>" } else { "" };
    for cell in cells {
        out += &format!(
            r#"<w:tc><w:tcPr><w:tcW w:w="{}" w:type="pct"/>{shade}</w:tcPr><w:p><w:r>{rpr}<w:t xml:space="preserve">{cell}</w:t></w:r></w:p></w:tc>"#,
            5000 / cells.len()
        );
    }
    out + "</w:tr>"
}
