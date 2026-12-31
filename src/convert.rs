//! Conversion dispatch shared by the desktop worker and the portable CLI.
use crate::{Result, csv_sheet, data, image_pdf, office};
use std::path::Path;

pub const OPERATIONS: &[&str] = &[
    "images-pdf",
    "office-import",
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
        "office-export" => office::export(file, dest),
        "odf-export" => office::export_odf(file, dest),
        "csv-sheet" => csv_sheet(file, dest),
        "csv-json" | "json-csv" | "format-json" => data(op, file, dest),
        _ => Err("Unsupported operation".into()),
    }
}
