//! Conversion dispatch shared by the desktop worker and the portable CLI.
use crate::{Result, csv_sheet, data, image_pdf, office};
use std::path::Path;

pub const OPERATIONS: &[&str] = &[
    "images-pdf",
    "office-import",
    #[cfg(any(feature = "desktop", feature = "portable-cli"))]
    "office-archive",
    #[cfg(any(feature = "desktop", feature = "portable-cli"))]
    "office-original",
    "office-export",
    "odf-export",
    "csv-sheet",
    "csv-json",
    "json-csv",
    "format-json",
];

pub fn staged(op: &str, inputs: &[impl AsRef<Path>], dest: &Path) -> Result<()> {
    if op == "images-pdf" {
        return image_pdf::write(inputs, dest);
    }
    let [input] = inputs else {
        return Err("Expected one input file".into());
    };
    let file = input.as_ref();
    if !file.is_file() {
        return Err("Select a regular file".into());
    }
    match op {
        "office-import" => office::import(file, dest),
        #[cfg(any(feature = "desktop", feature = "portable-cli"))]
        "office-archive" | "office-original" => archive(file, dest, op == "office-original"),
        "office-export" => office::export(file, dest),
        "odf-export" => office::export_odf(file, dest),
        "csv-sheet" => csv_sheet(file, dest),
        "csv-json" | "json-csv" | "format-json" => data(op, file, dest),
        _ => Err("Unsupported operation".into()),
    }
}

// Keep the entire source opaque. It is never unpacked into editable relationships,
// executed, or silently merged into a newly exported Office package.
#[cfg(any(feature = "desktop", feature = "portable-cli"))]
fn archive(file: &Path, dest: &Path, recover: bool) -> Result<()> {
    use base64::{Engine, engine::general_purpose::STANDARD};
    use std::{fs, io::Read};
    let limit = 32usize << 20;
    let mut data = Vec::new();
    fs::File::open(file)?
        .take(limit as u64 + 1)
        .read_to_end(&mut data)?;
    if data.len() > limit {
        return Err("32 MiB input limit".into());
    }
    let dir = tempfile::tempdir_in(dest.parent().ok_or("Invalid project destination")?)?;
    let manifest = dir.path().join("project.json");
    let source = dir.path().join("source");
    if recover {
        let project: serde_json::Value = serde_json::from_slice(&data)?;
        let bytes = STANDARD.decode(
            project["officeSource"]
                .as_str()
                .ok_or("No embedded Office source")?,
        )?;
        // A project from another user might contain unrelated bytes.
        fs::write(&source, &bytes)?;
        office::import(&source, &manifest)?;
        fs::write(dest, bytes)?;
    } else {
        if data.len() > 23 << 20 {
            return Err("Source too large to embed. Use a normal editable copy.".into());
        }
        fs::write(&source, &data)?;
        office::import(&source, &manifest)?;
        let mut project: serde_json::Value = serde_json::from_reader(fs::File::open(manifest)?)?;
        project["officeSource"] = STANDARD.encode(data).into();
        let bytes = serde_json::to_vec(&project)?;
        if bytes.len() > limit {
            return Err("Combined project exceeds 32 MiB. Use a normal editable copy.".into());
        }
        fs::write(dest, bytes)?;
    }
    Ok(())
}
