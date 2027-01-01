//! Sparse workbooks retain their original lexical values. A parallel type map
//! distinguishes literal strings from formulas and preserves v1 string cells.
use super::{Node, Result, Value, json, named, text};
use std::collections::BTreeMap;

pub(crate) const ROWS: usize = 1_048_576;
pub(crate) const COLS: usize = 16_384;
pub(crate) const MAX_CELLS: usize = 200_000;

pub(crate) fn address(mut col: usize, row: usize) -> String {
    let mut result = (row + 1).to_string();
    loop {
        result.insert(0, (b'A' + (col % 26) as u8) as char);
        if col < 26 {
            break;
        }
        col = col / 26 - 1;
    }
    result
}
pub(super) fn coordinates(s: &str) -> Option<(usize, usize)> {
    let n = s.bytes().take_while(u8::is_ascii_uppercase).count();
    if !(1..=3).contains(&n) || !matches!(s.as_bytes().get(n), Some(b'1'..=b'9')) {
        return None;
    }
    let col = s
        .bytes()
        .take(n)
        .fold(0, |v, b| v * 26 + (b - b'A' + 1) as usize);
    let row = s[n..].parse::<usize>().ok()?;
    (col <= COLS && row <= ROWS).then_some((row, col))
}

type Position = (usize, usize);

struct SharedFormula<'a> {
    origin: Position,
    end: Position,
    expression: &'a str,
}

impl SharedFormula<'_> {
    // Only expand the local grammar the writer can safely round-trip. Never
    // expand a declared rectangle, which can cover billions of empty cells.
    fn expand(&self, target: Position) -> Result<String> {
        let (r, c) = self.origin;
        if !(r..=self.end.0).contains(&target.0) || !(c..=self.end.1).contains(&target.1) {
            return Err("Cell outside shared formula range".into());
        }
        let mut out = String::from("=");
        let mut rest = self.expression;
        while !rest.is_empty() {
            if let Some(literal) = quoted_literal(rest) {
                out.push_str(literal);
                rest = &rest[literal.len()..];
                continue;
            }
            let n = rest
                .bytes()
                .take_while(|b| b.is_ascii_alphanumeric() || *b == b'$')
                .count();
            if n == 0 {
                out.push(rest.as_bytes()[0] as char);
                rest = &rest[1..];
                continue;
            }
            let (word, tail) = rest.split_at(n);
            rest = tail;
            if !word.contains('$')
                && (matches!(word.to_ascii_uppercase().as_str(), "TRUE" | "FALSE")
                    || word.bytes().all(|b| b.is_ascii_digit())
                    || tail.trim_start().starts_with('('))
            {
                out.push_str(word);
                continue;
            }
            let token = word.strip_prefix('$').unwrap_or(word);
            let cols = token.bytes().take_while(u8::is_ascii_alphabetic).count();
            let (column, row) = token.split_at(cols);
            let digits = row.strip_prefix('$').unwrap_or(row);
            let address_token = format!("{}{digits}", column.to_ascii_uppercase());
            let (y, x) = coordinates(&address_token).ok_or("Invalid shared reference")?;
            let x = if word.starts_with('$') {
                out.push('$');
                x
            } else {
                x + (target.1 - c)
            };
            let y = if row.starts_with('$') {
                y
            } else {
                y + (target.0 - r)
            };
            if y > ROWS || x > COLS {
                return Err("Shifted reference outside worksheet".into());
            }
            let shifted = address(x - 1, y - 1);
            let split = shifted.bytes().take_while(u8::is_ascii_uppercase).count();
            out.push_str(&shifted[..split]);
            if row.starts_with('$') {
                out.push('$');
            }
            out.push_str(&shifted[split..]);
        }
        Ok(out)
    }
}

fn shared_formulas<'a>(sheet: Node<'a, '_>) -> Result<BTreeMap<u32, SharedFormula<'a>>> {
    let mut groups = BTreeMap::new();
    for f in sheet
        .descendants()
        .filter(|n| named(*n, "f") && n.attribute("t") == Some("shared"))
    {
        let id = f.attribute("si").ok_or("Missing formula index")?.parse()?;
        let Some(expression) = f.text() else {
            if f.has_attribute("ref") {
                return Err("Empty shared formula master".into());
            }
            continue;
        };
        if expression.len() >= 1024 || !local_formula(expression) {
            return Err("Unsupported shared formula".into());
        }
        let range = f.attribute("ref").ok_or("Missing shared formula range")?;
        let (start, end) = range.split_once(':').unwrap_or((range, range));
        if f.parent().and_then(|c| c.attribute("r")) != Some(start) || groups.len() >= MAX_CELLS {
            return Err("Invalid shared formula master".into());
        }
        let origin = coordinates(start).ok_or("Invalid shared formula start")?;
        let end = coordinates(end).ok_or("Invalid shared formula end")?;
        if groups
            .insert(
                id,
                SharedFormula {
                    origin,
                    end,
                    expression,
                },
            )
            .is_some()
        {
            return Err("Duplicate shared formula master".into());
        }
    }
    Ok(groups)
}

pub(super) fn read(p: &mut Value, n: Node, shared: &[String], styles: &[u8]) -> Result<()> {
    if let Some(pane) = n.descendants().find(|x| {
        named(*x, "pane") && matches!(x.attribute("state"), Some("frozen" | "frozenSplit"))
    }) {
        for (attr, key, limit) in [
            ("xSplit", "frozenCols", COLS),
            ("ySplit", "frozenRows", ROWS),
        ] {
            let value = pane.attribute(attr).unwrap_or("0").parse::<f64>()?;
            if !(0.0..limit as f64).contains(&value) || value.fract() != 0.0 {
                return Err("Invalid frozen pane".into());
            }
            p[key] = (value as usize).into();
        }
    }
    let groups = shared_formulas(n)?;
    let mut types = json!({});
    let mut remaining = 24usize << 20;
    for c in n.descendants().filter(|n| named(*n, "c")) {
        let addr = c.attribute("r").ok_or("Missing cell address")?;
        if coordinates(addr).is_none() || types.get(addr).is_some() {
            return Err("Expected unique cells within A1:XFD1048576".into());
        }
        if types.as_object().unwrap().len() >= MAX_CELLS {
            return Err("Sheet exceeds 200,000 cells".into());
        }
        let child = |k| c.children().find(|x| named(*x, k));
        let raw = child("v").and_then(|x| x.text()).unwrap_or("");
        let (kind, value) = if let Some(f) = child("f") {
            let formula = match f.attribute("t").unwrap_or("normal") {
                "normal" => format!("={}", f.text().ok_or("Empty formula")?),
                "shared" => {
                    let id = f
                        .attribute("si")
                        .ok_or("Missing formula index")?
                        .parse::<u32>()?;
                    groups
                        .get(&id)
                        .ok_or("Missing shared formula master")?
                        .expand(coordinates(addr).unwrap())?
                }
                _ => return Err("Unsupported formula type".into()),
            };
            ("formula", formula)
        } else {
            match c.attribute("t").unwrap_or("n") {
                "s" => (
                    "text",
                    shared
                        .get(raw.parse::<usize>()?)
                        .ok_or("Missing shared string")?
                        .clone(),
                ),
                "inlineStr" => ("text", text(c)),
                "str" => ("text", raw.to_owned()),
                "b" => (
                    "boolean",
                    match raw {
                        "1" | "true" => "TRUE",
                        "0" | "false" => "FALSE",
                        _ => return Err("Invalid boolean".into()),
                    }
                    .into(),
                ),
                "n" if raw.is_empty() => ("blank", String::new()),
                "n" if number(raw) => ("number", raw.to_owned()),
                "e" => ("error", raw.to_owned()),
                "d" => ("date", raw.to_owned()),
                _ => return Err("Unsupported or invalid cell type".into()),
            }
        };
        if value.len() > 1024 {
            return Err("Cell exceeds 1024 bytes".into());
        }
        // Shared string indexes can expand a tiny input into a much larger sheet.
        remaining = remaining
            .checked_sub(value.len() + 2 * addr.len() + kind.len() + 12)
            .ok_or("Sheet exceeds the project import budget")?;
        if let Some(index) = c.attribute("s") {
            let index = index.parse::<usize>()?;
            let style = styles.get(index).copied().unwrap_or_default();
            if style != 0 {
                p["cellStyles"][addr] = style.into();
            }
        }
        types[addr] = kind.into();
        p["cells"][addr] = value.into();
    }
    p["cellTypes"] = types;
    Ok(())
}
pub(super) fn number(s: &str) -> bool {
    s.parse::<f64>().is_ok_and(f64::is_finite)
}
// Keep the local arithmetic allowlist independent from XML escaping.
// '$' inside a reference is safe. Do not allow functions disguised as addresses.
// Adjacent literals also cover escaped double quotes ("a""b"). Keep their
// UTF-8 bytes opaque while translating references and argument separators.
pub(super) fn quoted_literal(s: &str) -> Option<&str> {
    let end = s.strip_prefix('"')?.find('"')? + 2;
    Some(&s[..end])
}

pub(super) fn local_formula(f: &str) -> bool {
    if f.is_empty() {
        return false;
    }
    // Strip double-quoted string literals safely before scanning identifiers.
    let mut stripped = String::with_capacity(f.len());
    let mut in_str = false;
    let mut chars = f.chars().peekable();
    while let Some(c) = chars.next() {
        if c == '"' {
            if in_str && chars.peek() == Some(&'"') {
                chars.next();
            } else {
                in_str = !in_str;
            }
            continue;
        }
        if in_str {
            continue;
        }
        if !(c.is_ascii_alphanumeric() || "+-*/():. $,%^<=>&".contains(c)) {
            return false;
        }
        stripped.push(c);
    }
    if in_str {
        return false;
    }
    let upper = stripped.replace('$', "").to_ascii_uppercase();
    let mut rest = upper.as_str();
    while !rest.is_empty() {
        let n = rest.bytes().take_while(u8::is_ascii_alphanumeric).count();
        if n == 0 {
            rest = &rest[1..];
            continue;
        }
        let (token, tail) = rest.split_at(n);
        let call = tail.trim_start().starts_with('(');
        if call {
            if !matches!(
                token,
                "SUM"
                    | "MIN"
                    | "MAX"
                    | "AVERAGE"
                    | "COUNT"
                    | "IF"
                    | "IFERROR"
                    | "ISBLANK"
                    | "ISNUMBER"
                    | "ISTEXT"
                    | "ISERROR"
                    | "CHOOSE"
                    | "ABS"
                    | "INT"
                    | "NOT"
                    | "SQRT"
                    | "POWER"
                    | "MOD"
                    | "ROUND"
                    | "PRODUCT"
                    | "AND"
                    | "OR"
                    | "PI"
                    | "ROUNDUP"
                    | "ROUNDDOWN"
                    | "EXP"
                    | "LN"
                    | "LOG10"
                    | "SIGN"
                    | "TRUNC"
                    | "CEILING"
                    | "FLOOR"
                    | "SIN"
                    | "COS"
                    | "TAN"
                    | "ASIN"
                    | "ACOS"
                    | "ATAN"
                    | "RADIANS"
                    | "DEGREES"
                    | "TODAY"
                    | "DATE"
                    | "YEAR"
                    | "MONTH"
                    | "DAY"
                    | "LEN"
                    | "UPPER"
                    | "LOWER"
                    | "TRIM"
                    | "LEFT"
                    | "RIGHT"
                    | "MID"
                    | "CONCAT"
                    | "CONCATENATE"
                    | "EXACT"
                    | "VALUE"
                    | "SUBSTITUTE"
                    | "FIND"
                    | "COUNTIF"
                    | "SUMIF"
                    | "AVERAGEIF"
                    | "INDEX"
                    | "MATCH"
                    | "VLOOKUP"
                    | "HLOOKUP"
            ) {
                return false;
            }
        } else if !matches!(token, "TRUE" | "FALSE")
            && coordinates(token).is_none()
            && !token.bytes().all(|b| b.is_ascii_digit())
        {
            return false;
        }
        rest = tail;
    }
    true
}
// Only permit qualifiers resolving to worksheets in this workbook. Keep external
// books, DDE and unfamiliar functions out of executable export expressions.
fn workbook_formula(raw: &str, names: &std::collections::HashSet<String>) -> bool {
    if !raw.contains('!') {
        return local_formula(raw);
    }
    let mut reduced = String::new();
    let mut rest = raw;
    while !rest.is_empty() {
        if let Some(literal) = quoted_literal(rest) {
            reduced.push_str(literal);
            rest = &rest[literal.len()..];
            continue;
        }
        let (name, tail) = if rest.starts_with('\'') {
            let mut chars = rest[1..].chars();
            let mut name = String::new();
            loop {
                match chars.next() {
                    None => return false,
                    Some('\'') if chars.as_str().starts_with('\'') => {
                        chars.next();
                        name.push('\'');
                    }
                    Some('\'') => break,
                    Some(c) => name.push(c),
                }
            }
            (name, chars.as_str())
        } else {
            let n: usize = rest
                .chars()
                .take_while(|c| c.is_alphanumeric() || matches!(c, '_' | '.'))
                .map(char::len_utf8)
                .sum();
            if n == 0 {
                let c = rest.chars().next().unwrap();
                reduced.push(c);
                rest = &rest[c.len_utf8()..];
                continue;
            }
            (rest[..n].to_owned(), &rest[n..])
        };
        if let Some(after) = tail.strip_prefix('!') {
            if !names.contains(&name.to_lowercase()) {
                return false;
            }
            let len = after
                .bytes()
                .take_while(|b| b.is_ascii_alphanumeric() || *b == b'$')
                .count();
            if coordinates(&after[..len].replace('$', "").to_ascii_uppercase()).is_none() {
                return false;
            }
            rest = after;
        } else {
            if rest.starts_with('\'') {
                return false;
            }
            reduced += &name;
            rest = tail;
        }
    }
    local_formula(&reduced)
}

pub(super) fn rows(p: &Value, names: &std::collections::HashSet<String>) -> Result<String> {
    use super::write::escape;
    let cells = p["cells"].as_object().ok_or("Expected cells")?;
    if cells.len() > MAX_CELLS {
        return Err("Sheet exceeds 200,000 cells".into());
    }
    if let Some(t) = p.get("cellTypes") {
        if !t.as_object().is_some_and(|m| {
            m.iter()
                .all(|(k, v)| cells.contains_key(k) && v.is_string())
        }) {
            return Err("Invalid cell types".into());
        }
    }
    if let Some(styles) = p.get("cellStyles") {
        if !styles.as_object().is_some_and(|m| {
            m.iter()
                .all(|(k, v)| cells.contains_key(k) && v.as_u64().is_some_and(|n| n < 16))
        }) {
            return Err("Invalid sheet style".into());
        }
    }
    let mut sorted = BTreeMap::new();
    for (key, v) in cells {
        sorted.insert(
            coordinates(key).ok_or("Invalid address")?,
            (key, v.as_str().ok_or("Invalid cell")?),
        );
    }
    let mut rows = String::new();
    let mut current = 0;
    for ((y, _), (key, raw)) in sorted {
        if raw.len() > 1024 {
            return Err("Oversized cell".into());
        }
        if y != current {
            if current != 0 {
                rows += "</row>";
            }
            rows += &format!(r#"<row r="{y}">"#);
            current = y;
        }
        let kind = p["cellTypes"][key].as_str().unwrap_or_else(|| {
            if raw.starts_with('=') {
                "formula"
            } else if raw
                .parse::<f64>()
                .is_ok_and(|n| n.is_finite() && n.to_string() == raw)
            {
                "number"
            } else {
                "text"
            }
        });
        let style = p["cellStyles"][key].as_u64().unwrap_or_default();
        let value = escape(raw)?;
        let body = match kind {
            "formula"
                if raw
                    .strip_prefix('=')
                    .is_some_and(|f| workbook_formula(f, names)) =>
            {
                format!(r#"<c r="{key}" s="{style}"><f>{}</f></c>"#, &value[1..])
            }
            "number" if number(raw) => format!(r#"<c r="{key}" s="{style}"><v>{value}</v></c>"#),
            "boolean" if raw == "TRUE" || raw == "FALSE" => format!(
                r#"<c r="{key}" s="{style}" t="b"><v>{}</v></c>"#,
                u8::from(raw == "TRUE")
            ),
            "error" => format!(r#"<c r="{key}" s="{style}" t="e"><v>{value}</v></c>"#),
            "date" => format!(r#"<c r="{key}" s="{style}" t="d"><v>{value}</v></c>"#),
            "blank" if raw.is_empty() => format!(r#"<c r="{key}" s="{style}"/>"#),
            "text" => format!(
                r#"<c r="{key}" s="{style}" t="inlineStr"><is><t xml:space="preserve">{value}</t></is></c>"#
            ),
            _ => {
                return Err(
                    "Invalid cell value or unsupported formula. Use local arithmetic and ranges."
                        .into(),
                );
            }
        };
        rows += &body;
    }
    if current != 0 {
        rows += "</row>";
    }
    Ok(rows)
}
#[test]
fn limits() {
    assert_eq!(address(COLS - 1, ROWS - 1), "XFD1048576");
    assert_eq!(coordinates("XFD1048576"), Some((ROWS, COLS)));
    for invalid in ["A01", "XFE1", "A1048577", "AB+1", "a1"] {
        assert!(coordinates(invalid).is_none());
    }
    assert!(local_formula("SUM($AA$1:AC100)+XFD1048576"));
    assert!(local_formula("LOG10(A1)"));
    assert!(!local_formula("HYPERLINK(\"https://x\")"));
}
