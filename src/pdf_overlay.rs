//! Pure portable PDF overlay generator (zero OS dependencies).
//! Produces minimal PDF 1.4 transparent pages for watermarks and page numbers
//! using standard Helvetica and ExtGState alpha.
use crate::Result;
use std::fmt::Write as _;

fn pdf_escape(text: &str) -> String {
    let mut out = String::with_capacity(text.len() + 8);
    for ch in text.chars() {
        match ch {
            '\\' => out.push_str("\\\\"),
            '(' => out.push_str("\\("),
            ')' => out.push_str("\\)"),
            c if c.is_ascii() && !c.is_ascii_control() => out.push(c),
            _ => out.push('?'),
        }
    }
    out
}

fn assemble_pdf(objects: Vec<Vec<u8>>) -> Vec<u8> {
    let mut out = Vec::with_capacity(1024);
    out.extend_from_slice(b"%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
    let mut offsets = Vec::with_capacity(objects.len() + 1);
    offsets.push(0usize);
    for (i, obj) in objects.iter().enumerate() {
        offsets.push(out.len());
        let header = format!("{} 0 obj\n", i + 1);
        out.extend_from_slice(header.as_bytes());
        out.extend_from_slice(obj);
        out.extend_from_slice(b"\nendobj\n");
    }
    let xref_pos = out.len();
    let _ = writeln!(out_str_adapter(&mut out), "xref\n0 {}", objects.len() + 1);
    out.extend_from_slice(b"0000000000 65535 f \n");
    for offset in offsets.iter().skip(1) {
        let line = format!("{offset:010} 00000 n \n");
        out.extend_from_slice(line.as_bytes());
    }
    let trailer = format!(
        "trailer\n<< /Size {} /Root 1 0 R >>\nstartxref\n{}\n%%EOF\n",
        objects.len() + 1,
        xref_pos
    );
    out.extend_from_slice(trailer.as_bytes());
    out
}

struct ByteWriter<'a>(&'a mut Vec<u8>);
impl std::fmt::Write for ByteWriter<'_> {
    fn write_str(&mut self, s: &str) -> std::fmt::Result {
        self.0.extend_from_slice(s.as_bytes());
        Ok(())
    }
}
fn out_str_adapter(buf: &mut Vec<u8>) -> ByteWriter<'_> {
    ByteWriter(buf)
}

/// Build a single-page transparent watermark PDF matching `width` × `height` points.
pub fn watermark_pdf(
    text: &str,
    width: f64,
    height: f64,
    opacity: f64,
    angle_deg: f64,
    rgb: [f64; 3],
) -> Result<Vec<u8>> {
    let clean = text.trim();
    if clean.is_empty() || clean.len() > 240 {
        return Err("Watermark text must be 1–240 characters".into());
    }
    if !width.is_finite() || !height.is_finite() || width < 10.0 || height < 10.0 {
        return Err("Invalid page dimensions".into());
    }
    let alpha = opacity.clamp(0.03, 1.0);
    let r = rgb[0].clamp(0.0, 1.0);
    let g = rgb[1].clamp(0.0, 1.0);
    let b = rgb[2].clamp(0.0, 1.0);
    let rad = angle_deg.to_radians();
    let (s, c) = rad.sin_cos();
    let font_size = (width.min(height) * 0.085).clamp(14.0, 96.0);
    let est_w = clean.chars().count() as f64 * font_size * 0.52;
    let cx = width * 0.5;
    let cy = height * 0.5;
    let tx = cx - (est_w * 0.5) * c + (font_size * 0.3) * s;
    let ty = cy - (est_w * 0.5) * s - (font_size * 0.3) * c;
    let content = format!(
        "q /GS1 gs {r:.3} {g:.3} {b:.3} rg BT /F1 {font_size:.2} Tf {c:.5} {s:.5} {:.5} {c:.5} {tx:.2} {ty:.2} Tm ({}) Tj ET Q\n",
        -s,
        pdf_escape(clean)
    );
    let objects = vec![
        b"<< /Type /Catalog /Pages 2 0 R >>".to_vec(),
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>".to_vec(),
        format!(
            "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {width:.2} {height:.2}] /Resources << /Font << /F1 4 0 R >> /ExtGState << /GS1 5 0 R >> >> /Contents 6 0 R >>"
        ).into_bytes(),
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold >>".to_vec(),
        format!("<< /Type /ExtGState /ca {alpha:.3} /CA {alpha:.3} >>").into_bytes(),
        format!(
            "<< /Length {} >>\nstream\n{}endstream",
            content.len(),
            content
        ).into_bytes(),
    ];
    Ok(assemble_pdf(objects))
}

/// Build an N-page transparent page-number overlay PDF.
/// `position`: `"bottom-center"`, `"bottom-right"`, `"bottom-left"`, `"top-center"`, `"top-right"`.
pub fn page_numbers_pdf(
    sizes: &[(f64, f64)],
    start_number: u32,
    position: &str,
    prefix: &str,
    show_total: bool,
) -> Result<Vec<u8>> {
    if sizes.is_empty() || sizes.len() > 20_000 {
        return Err("Unsupported page count".into());
    }
    if prefix.len() > 48 {
        return Err("Prefix too long".into());
    }
    let total = sizes.len() as u32 + start_number.saturating_sub(1);
    let mut objects: Vec<Vec<u8>> = Vec::with_capacity(4 + sizes.len() * 2);
    objects.push(b"<< /Type /Catalog /Pages 2 0 R >>".to_vec());
    // Placeholder for /Pages (obj 2), /Font (obj 3), /ExtGState (obj 4)
    objects.push(Vec::new());
    objects.push(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>".to_vec());
    objects.push(b"<< /Type /ExtGState /ca 0.78 /CA 0.78 >>".to_vec());

    let mut kids = Vec::with_capacity(sizes.len());
    for (idx, &(w, h)) in sizes.iter().enumerate() {
        let page_obj_num = objects.len() + 1;
        let content_obj_num = page_obj_num + 1;
        let num = start_number.saturating_add(idx as u32);
        let label = if show_total {
            format!("{prefix}{num} / {total}")
        } else {
            format!("{prefix}{num}")
        };
        let font_size = (w.min(h) * 0.017).clamp(8.5, 13.0);
        let est_w = label.chars().count() as f64 * font_size * 0.5;
        let margin = 26.0;
        let x = match position {
            "bottom-left" | "top-left" => margin,
            "bottom-right" | "top-right" => (w - margin - est_w).max(margin),
            _ => ((w - est_w) * 0.5).max(margin),
        };
        let y = if position.starts_with("top") {
            (h - margin).max(margin)
        } else {
            margin
        };
        let content = format!(
            "q /GS1 gs 0.22 0.24 0.28 rg BT /F1 {font_size:.2} Tf 1 0 0 1 {x:.2} {y:.2} Tm ({}) Tj ET Q\n",
            pdf_escape(&label)
        );
        objects.push(
            format!(
                "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {w:.2} {h:.2}] /Resources << /Font << /F1 3 0 R >> /ExtGState << /GS1 4 0 R >> >> /Contents {content_obj_num} 0 R >>"
            )
            .into_bytes(),
        );
        objects.push(
            format!(
                "<< /Length {} >>\nstream\n{}endstream",
                content.len(),
                content
            )
            .into_bytes(),
        );
        kids.push(format!("{page_obj_num} 0 R"));
    }
    objects[1] = format!(
        "<< /Type /Pages /Kids [{}] /Count {} >>",
        kids.join(" "),
        sizes.len()
    )
    .into_bytes();
    Ok(assemble_pdf(objects))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn generates_valid_watermark_and_page_numbers() {
        let wm = watermark_pdf("CONFIDENTIAL (Draft)", 612.0, 792.0, 0.22, 42.0, [0.5, 0.1, 0.1]).unwrap();
        let text = String::from_utf8_lossy(&wm);
        assert!(text.starts_with("%PDF-1.4\n"));
        assert!(text.contains("CONFIDENTIAL \\(Draft\\)"));
        assert!(text.contains("%%EOF"));

        let pn = page_numbers_pdf(&[(612.0, 792.0), (792.0, 612.0)], 1, "bottom-center", "Page ", true).unwrap();
        let ptext = String::from_utf8_lossy(&pn);
        assert!(ptext.contains("/Count 2"));
        assert!(ptext.contains("Page 1 / 2"));
        assert!(ptext.contains("Page 2 / 2"));
        assert!(watermark_pdf("", 612.0, 792.0, 0.2, 45.0, [0.0; 3]).is_err());
    }
}
