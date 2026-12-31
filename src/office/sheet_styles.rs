//! A fixed, small style table for PRISM's native spreadsheet controls.
use super::{Result, named, xml};
pub(super) fn read(data: &str) -> Result<Vec<u8>> {
    let doc = xml(data)?;
    let root = doc.root_element();
    let section = |tag| {
        root.children()
            .find(|n| named(*n, tag))
            .into_iter()
            .flat_map(|n| n.children().filter(|c| c.is_element()))
    };
    let date_ids: std::collections::HashSet<_> = section("numFmts")
        .filter(|n| {
            n.attribute("formatCode").is_some_and(|s| {
                matches!(
                    s.to_ascii_lowercase().as_str(),
                    "yyyy-mm-dd" | "yyyy/mm/dd" | "mm/dd/yyyy" | "dd/mm/yyyy"
                )
            })
        })
        .filter_map(|n| n.attribute("numFmtId"))
        .collect();
    let bold: Vec<bool> = section("fonts")
        .map(|n| {
            n.children()
                .any(|b| named(b, "b") && !matches!(b.attribute("val"), Some("0" | "false")))
        })
        .collect();
    let fill: Vec<bool> = section("fills")
        .map(|n| {
            n.descendants().any(|fg| {
                named(fg, "fgColor")
                    && fg
                        .attribute("rgb")
                        .is_some_and(|s| s.eq_ignore_ascii_case("FFFFE599"))
            })
        })
        .collect();
    section("cellXfs")
        .filter(|x| named(*x, "xf"))
        .map(|x| {
            let font = x.attribute("fontId").unwrap_or("0").parse::<usize>()?;
            let bg = x.attribute("fillId").unwrap_or("0").parse::<usize>()?;
            let number = match x.attribute("numFmtId") {
                Some("2") => 4,
                Some("10") => 8,
                Some("14" | "15" | "16" | "17") => 12,
                Some(id) if date_ids.contains(id) => 12,
                _ => 0,
            };
            Ok(number
                | u8::from(*bold.get(font).unwrap_or(&false))
                | (u8::from(*fill.get(bg).unwrap_or(&false)) << 1))
        })
        .collect()
}
pub(super) fn write() -> String {
    let mut body = String::from(
        r#"<styleSheet xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><fonts count="2"><font><sz val="11"/><name val="Calibri"/></font><font><b/><sz val="11"/><name val="Calibri"/></font></fonts><fills count="3"><fill><patternFill patternType="none"/></fill><fill><patternFill patternType="gray125"/></fill><fill><patternFill patternType="solid"><fgColor rgb="FFFFE599"/><bgColor indexed="64"/></patternFill></fill></fills><borders count="1"><border/></borders><cellStyleXfs count="1"><xf numFmtId="0" fontId="0" fillId="0" borderId="0"/></cellStyleXfs><cellXfs count="16">"#,
    );
    for style in 0usize..16 {
        let number = [0, 2, 10, 14][style >> 2];
        let font = style & 1;
        let fill = style & 2;
        body += &format!(
            r#"<xf numFmtId="{number}" fontId="{font}" fillId="{fill}" borderId="0" xfId="0" applyFont="1" applyFill="1" applyNumberFormat="1"/>"#
        );
    }
    body += r#"</cellXfs><cellStyles count="1"><cellStyle name="Normal" xfId="0" builtinId="0"/></cellStyles></styleSheet>"#;
    body
}
