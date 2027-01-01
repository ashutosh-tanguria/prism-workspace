//! Portable PRISM formats and wire rules. No dependency on the native shell.
pub mod transport;
use serde_json::Value;
use std::{
    fs::{self, File},
    io::Write,
    path::Path,
};
pub type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
pub fn data(op: &str, file: &Path, out: &Path) -> Result<()> {
    if fs::metadata(file)?.len() > 32 << 20 {
        return Err("32 MiB data limit".into());
    }
    let mut f = File::create(out)?;
    if op == "csv-json" {
        let mut r = csv::Reader::from_path(file)?;
        let h = r.headers()?.clone();
        if h.iter().collect::<std::collections::HashSet<_>>().len() != h.len() {
            return Err("Repeated column name".into());
        }
        write!(f, "[")?;
        for (i, row) in r.records().enumerate() {
            if i > 0 {
                writeln!(f, ",")?
            }
            let map: serde_json::Map<_, _> = h
                .iter()
                .zip(row?.iter())
                .map(|(k, v)| (k.into(), Value::from(v)))
                .collect();
            serde_json::to_writer(&f, &map)?;
        }
        write!(f, "]")?;
    } else {
        let json: Value = serde_json::from_reader(File::open(file)?)?;
        if op == "format-json" {
            serde_json::to_writer_pretty(&f, &json)?;
        } else {
            let rows = json.as_array().ok_or("Expected array")?;
            let keys: Vec<_> = rows
                .first()
                .and_then(Value::as_object)
                .ok_or("Expected records")?
                .keys()
                .collect();
            let mut w = csv::Writer::from_writer(f);
            w.write_record(&keys)?;
            for row in rows {
                if row
                    .as_object()
                    .is_none_or(|m| m.keys().ne(keys.iter().copied()))
                {
                    return Err("Inconsistent fields".into());
                }
                w.write_record(keys.iter().map(|k| {
                    row[*k]
                        .as_str()
                        .map(String::from)
                        .unwrap_or_else(|| row[*k].to_string())
                }))?;
            }
            w.flush()?;
        }
    }
    Ok(())
}

pub fn csv_sheet(file: &Path, out: &Path) -> Result<()> {
    if file.metadata()?.len() > 1024 * 1024 {
        return Err("CSV exceeds 1 MiB".into());
    }
    let mut reader = csv::ReaderBuilder::new()
        .has_headers(false)
        .flexible(true)
        .from_path(file)?;
    use office::grid;
    let mut cells = serde_json::Map::new();
    let mut types = serde_json::Map::new();
    for (row, record) in reader.records().enumerate() {
        let row_data = record?;
        if row >= grid::ROWS || row_data.len() > grid::COLS {
            return Err("Sheet exceeds XLSX bounds".into());
        }
        for (col, value) in row_data.iter().enumerate() {
            if value.contains(['\0', '\n', '\r']) || value.chars().count() > 240 {
                return Err("Use single-line fields of at most 240 characters".into());
            }
            if value.is_empty() {
                continue;
            }
            if cells.len() >= grid::MAX_CELLS {
                return Err("Sheet exceeds 200,000 cells".into());
            }
            let key = grid::address(col, row);
            let numeric = value
                .parse::<f64>()
                .is_ok_and(|n| n.is_finite() && n.to_string() == value);
            types.insert(
                key.clone(),
                Value::from(if numeric { "number" } else { "text" }),
            );
            cells.insert(key, Value::String(value.to_owned()));
        }
    }
    serde_json::to_writer(
        File::create(out)?,
        &serde_json::json!({"prism":1,"kind":3,"layout":1,"pages":[{"body":"","notes":"","paper":0,"font":0,"layers":[],"cells":cells,"cellTypes":types}]}),
    )?;
    Ok(())
}

/// PR1 sends a single UTF-8 basename, never an absolute path.
pub fn validate_transfer(name: &str, size: u64) -> Result<()> {
    if name.is_empty()
        || name.len() > 255
        || name.starts_with('.')
        || name.contains(['/', '\\'])
        || name.chars().any(char::is_control)
    {
        return Err("Invalid name".into());
    }
    if size > 16 << 30 {
        return Err("16 GiB limit".into());
    }
    Ok(())
}

#[test]
fn wire_boundaries() {
    assert!(validate_transfer("फ़ाइल 01.pdf", 16 << 30).is_ok());
    for invalid in ["../a", "a/b", "a\\b", "a\n", ".hidden", &"é".repeat(128)] {
        assert!(validate_transfer(invalid, 0).is_err());
    }
    assert!(validate_transfer("a", (16 << 30) + 1).is_err());
}
pub mod convert;
pub mod image_pdf;
pub mod office;
pub mod pdf_overlay;
pub mod platform_contract;
pub mod tokens;
