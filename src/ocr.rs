//! Raster OCR copies are deliberately separate from the original PDF.
use super::{Command, File, Path, Result, Write, fs, run};

pub fn recognize(src: &Path, staged: &Path, searchable: bool, languages: &str) -> Result<()> {
    let languages = if languages.is_empty() {
        "eng"
    } else {
        languages
    };
    if languages.len() > 96
        || languages.split('+').any(|s| {
            s.is_empty() || !s.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'_') || s == "osd"
        })
    {
        return Err("Use installed OCR codes such as eng or eng+hin".into());
    }
    let models = Command::new("tesseract").arg("--list-langs").output()?;
    let installed = String::from_utf8_lossy(&models.stdout);
    if !models.status.success()
        || languages
            .split('+')
            .any(|code| !installed.lines().any(|line| line.trim() == code))
    {
        return Err(format!(
            "Missing OCR model. Installed codes: {}",
            installed
                .lines()
                .skip(1)
                .filter(|s| *s != "osd")
                .collect::<Vec<_>>()
                .join(", ")
        )
        .into());
    }
    let dir = staged.parent().ok_or("Missing staging folder")?;
    let pdf = src
        .extension()
        .is_some_and(|s| s.eq_ignore_ascii_case("pdf"));
    if !pdf && !searchable {
        return run(Command::new("tesseract")
            .arg(src)
            .args(["stdout", "-l", languages])
            .stdout(File::create(staged)?));
    }
    if !pdf {
        return Err("Select a PDF to create a searchable copy".into());
    }
    let snapshot = dir.join("input.pdf");
    if src.metadata()?.len() > 512 << 20 {
        return Err("PDF exceeds 512 MiB".into());
    }
    fs::copy(src, &snapshot)?;
    let sizes = super::pdf_tools::page_sizes(&snapshot)?;
    if sizes.is_empty() {
        return Err("PDF contains no pages".into());
    }
    let mut text = if searchable {
        None
    } else {
        Some(File::create(staged)?)
    };
    let mut merge = Command::new("qpdf");
    merge.args(["--empty", "--pages"]);
    let mut left = 512u64 << 20;
    let image = dir.join("scan.png");
    for (index, (w, h)) in sizes.iter().enumerate() {
        let page = (index + 1).to_string();
        let dpi = (3200. * 72. / w.max(*h)).floor().min(200.) as u32;
        if dpi < 70 {
            return Err(format!("Page {page} exceeds the OCR raster limit").into());
        }
        run(Command::new("pdftoppm")
            .args([
                "-singlefile",
                "-cropbox",
                "-png",
                "-f",
                &page,
                "-l",
                &page,
                "-r",
                &dpi.to_string(),
            ])
            .arg(&snapshot)
            .arg(dir.join("scan")))?;
        let mut ocr = Command::new("tesseract");
        ocr.env("OMP_THREAD_LIMIT", "2").arg(&image).args([
            "stdout",
            "-l",
            languages,
            "--dpi",
            &dpi.to_string(),
        ]);
        if let Some(file) = &mut text {
            if index > 0 {
                writeln!(file, "\n")?;
            }
            writeln!(file, "--- Page {page} ---")?;
            run(ocr.stdout(file.try_clone()?))?;
        } else {
            let part = dir.join(format!("ocr-{page}.pdf"));
            run(ocr.arg("pdf").stdout(File::create(&part)?))?;
            left = left
                .checked_sub(part.metadata()?.len())
                .ok_or("OCR copy exceeds 512 MiB")?;
            merge.arg(part).arg("1");
        }
        fs::remove_file(&image)?;
    }
    if searchable {
        run(merge.arg("--").arg(staged))?;
    }
    Ok(())
}
