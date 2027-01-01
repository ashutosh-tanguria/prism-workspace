//! Pure portable PDF overlay generator (zero OS dependencies).
//! Produces minimal PDF 1.4 transparent pages for watermarks and page numbers
//! using standard Helvetica and ExtGState alpha.
use crate::Result;
use flate2::{Compression, write::ZlibEncoder};
use std::fmt::Write as _;
use std::io::Write as _;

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

/// Build a single-page transparent text overlay PDF at explicit coordinates.
/// Coordinates are percentages from the top-left of the page; size is in points.
pub fn text_overlay_pdf(
    text: &str,
    width: f64,
    height: f64,
    x_pct: f64,
    y_pct: f64,
    size: f64,
    rgb: [f64; 3],
    opacity: f64,
    italic: bool,
    angle_deg: f64,
) -> Result<Vec<u8>> {
    let clean = text.trim();
    if clean.is_empty() || clean.chars().count() > 240 {
        return Err("Overlay text must be 1–240 characters".into());
    }
    if !width.is_finite() || !height.is_finite() || width < 10.0 || height < 10.0 {
        return Err("Invalid page dimensions".into());
    }
    if !x_pct.is_finite()
        || !y_pct.is_finite()
        || !(0.0..=100.0).contains(&x_pct)
        || !(0.0..=100.0).contains(&y_pct)
        || !size.is_finite()
        || !(4.0..=240.0).contains(&size)
    {
        return Err("Coordinates must be 0–100% and size 4–240 points".into());
    }
    let alpha = opacity.clamp(0.03, 1.0);
    let x = width * x_pct / 100.0;
    let y = height * (1.0 - y_pct / 100.0);
    let rad = angle_deg.clamp(-180.0, 180.0).to_radians();
    let (s, c) = rad.sin_cos();
    let content = format!(
        "q /GS1 gs {:.3} {:.3} {:.3} rg BT /F1 {:.2} Tf {:.5} {:.5} {:.5} {:.5} {:.2} {:.2} Tm ({}) Tj ET Q\n",
        rgb[0].clamp(0.0, 1.0),
        rgb[1].clamp(0.0, 1.0),
        rgb[2].clamp(0.0, 1.0),
        size,
        c,
        s,
        -s,
        c,
        x,
        y,
        pdf_escape(clean)
    );
    let font = if italic {
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Oblique >>"
    } else {
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
    };
    let objects = vec![
        b"<< /Type /Catalog /Pages 2 0 R >>".to_vec(),
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>".to_vec(),
        format!("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {width:.2} {height:.2}] /Resources << /Font << /F1 4 0 R >> /ExtGState << /GS1 5 0 R >> >> /Contents 6 0 R >>").into_bytes(),
        font.as_bytes().to_vec(),
        format!("<< /Type /ExtGState /ca {alpha:.3} /CA {alpha:.3} >>").into_bytes(),
        format!("<< /Length {} >>\nstream\n{}endstream", content.len(), content).into_bytes(),
    ];
    Ok(assemble_pdf(objects))
}

/// Build a transparent image or signature stamp overlay sized to one page.
/// The image is decoded locally with bounded pixel limits; alpha becomes a soft mask.
pub fn image_overlay_pdf(
    path: &std::path::Path,
    width: f64,
    height: f64,
    x_pct: f64,
    y_pct: f64,
    w_pct: f64,
    h_pct: f64,
    opacity: f64,
) -> Result<Vec<u8>> {
    if !width.is_finite() || !height.is_finite() || width < 10.0 || height < 10.0 {
        return Err("Invalid page dimensions".into());
    }
    if !(0.0..=100.0).contains(&x_pct)
        || !(0.0..=100.0).contains(&y_pct)
        || !(1.0..=100.0).contains(&w_pct)
        || !(1.0..=100.0).contains(&h_pct)
    {
        return Err("Use positions 0–100% and size 1–100%".into());
    }
    if x_pct + w_pct > 100.001 || y_pct + h_pct > 100.001 {
        return Err("Overlay must fit inside the page".into());
    }
    let meta = std::fs::metadata(path)?;
    if !meta.is_file() || meta.len() > 64 << 20 {
        return Err("Select a regular image up to 64 MiB".into());
    }
    let mut reader = image::ImageReader::open(path)?.with_guessed_format()?;
    let mut limits = image::Limits::default();
    limits.max_image_width = Some(8192);
    limits.max_image_height = Some(8192);
    limits.max_alloc = Some(128 << 20);
    reader.limits(limits);
    let mut decoder = reader.into_decoder()?;
    use image::ImageDecoder;
    let (pw, ph) = decoder.dimensions();
    if pw == 0 || ph == 0 || u64::from(pw) * u64::from(ph) > 16_000_000 {
        return Err("Unsupported image dimensions".into());
    }
    let orientation = decoder.orientation()?;
    let mut img = image::DynamicImage::from_decoder(decoder)?;
    img.apply_orientation(orientation);
    let (pw, ph) = (img.width(), img.height());
    let has_alpha = img.color().has_alpha();
    let rgba = img.to_rgba8();
    let mut zip = ZlibEncoder::new(Vec::new(), Compression::default());
    if has_alpha {
        let mask: Vec<u8> = rgba.pixels().map(|p| p[3]).collect();
        let mut mzip = ZlibEncoder::new(Vec::new(), Compression::default());
        mzip.write_all(&mask)?;
        zip.write_all(
            &rgba
                .pixels()
                .flat_map(|p| [p[0], p[1], p[2]])
                .collect::<Vec<_>>(),
        )?;
        let image_data = zip.finish()?;
        let mask_data = mzip.finish()?;
        let alpha = opacity.clamp(0.03, 1.0);
        let dx = width * x_pct / 100.0;
        let dw = width * w_pct / 100.0;
        let dy = height * (1.0 - (y_pct + h_pct) / 100.0);
        let dh = height * h_pct / 100.0;
        let content = format!("q /GS1 gs {dw:.2} 0 0 {dh:.2} {dx:.2} {dy:.2} cm /Im Do Q\n");
        let objects = vec![
            b"<< /Type /Catalog /Pages 2 0 R >>".to_vec(),
            b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>".to_vec(),
            format!("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {width:.2} {height:.2}] /Resources << /XObject << /Im 4 0 R >> /ExtGState << /GS1 6 0 R >> >> /Contents 7 0 R >>").into_bytes(),
            format!("<< /Type /XObject /Subtype /Image /Width {pw} /Height {ph} /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /SMask 5 0 R /Length {} >>\nstream\n", image_data.len()).into_bytes(),
            b"placeholder-mask".to_vec(),
            format!("<< /Type /ExtGState /ca {alpha:.3} /CA {alpha:.3} >>").into_bytes(),
            format!("<< /Length {} >>\nstream\n{}endstream", content.len(), content).into_bytes(),
        ];
        let mut objects = objects;
        objects[4] = format!("<< /Type /XObject /Subtype /Image /Width {pw} /Height {ph} /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /FlateDecode /Length {} >>\nstream\n", mask_data.len()).into_bytes();
        // Rebuild streams with their data appended after the dictionary header.
        let mut out = Vec::new();
        out.extend_from_slice(b"%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
        let mut offsets = Vec::new();
        for (i, obj) in objects.iter().enumerate() {
            offsets.push(out.len());
            out.extend_from_slice(format!("{} 0 obj\n", i + 1).as_bytes());
            if i == 3 {
                out.extend_from_slice(obj);
                out.extend_from_slice(&image_data);
                out.extend_from_slice(b"\nendstream\nendobj\n");
            } else if i == 4 {
                out.extend_from_slice(obj);
                out.extend_from_slice(&mask_data);
                out.extend_from_slice(b"\nendstream\nendobj\n");
            } else {
                out.extend_from_slice(obj);
                out.extend_from_slice(b"\nendobj\n");
            }
        }
        let xref_pos = out.len();
        writeln!(out_str_adapter(&mut out), "xref\n0 {}", offsets.len() + 1)?;
        out.extend_from_slice(b"0000000000 65535 f \n");
        for offset in &offsets {
            out.extend_from_slice(format!("{offset:010} 00000 n \n").as_bytes());
        }
        out.extend_from_slice(
            format!(
                "trailer\n<< /Size {} /Root 1 0 R >>\nstartxref\n{}\n%%EOF\n",
                offsets.len() + 1,
                xref_pos
            )
            .as_bytes(),
        );
        return Ok(out);
    }
    let pixels: Vec<u8> = rgba.pixels().flat_map(|p| [p[0], p[1], p[2]]).collect();
    zip.write_all(&pixels)?;
    let image_data = zip.finish()?;
    let alpha = opacity.clamp(0.03, 1.0);
    let dx = width * x_pct / 100.0;
    let dw = width * w_pct / 100.0;
    let dy = height * (1.0 - (y_pct + h_pct) / 100.0);
    let dh = height * h_pct / 100.0;
    let content = format!("q /GS1 gs {dw:.2} 0 0 {dh:.2} {dx:.2} {dy:.2} cm /Im Do Q\n");
    let objects = vec![
        b"<< /Type /Catalog /Pages 2 0 R >>".to_vec(),
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>".to_vec(),
        format!("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {width:.2} {height:.2}] /Resources << /XObject << /Im 4 0 R >> /ExtGState << /GS1 5 0 R >> >> /Contents 6 0 R >>").into_bytes(),
        format!("<< /Type /XObject /Subtype /Image /Width {pw} /Height {ph} /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /Length {} >>\nstream\n", image_data.len()).into_bytes(),
        format!("<< /Type /ExtGState /ca {alpha:.3} /CA {alpha:.3} >>").into_bytes(),
        format!("<< /Length {} >>\nstream\n{}endstream", content.len(), content).into_bytes(),
    ];
    let mut out = Vec::new();
    out.extend_from_slice(b"%PDF-1.4\n%\xE2\xE3\xCF\xD3\n");
    let mut offsets = Vec::new();
    for (i, obj) in objects.iter().enumerate() {
        offsets.push(out.len());
        out.extend_from_slice(format!("{} 0 obj\n", i + 1).as_bytes());
        if i == 3 {
            out.extend_from_slice(obj);
            out.extend_from_slice(&image_data);
            out.extend_from_slice(b"\nendstream\nendobj\n");
        } else {
            out.extend_from_slice(obj);
            out.extend_from_slice(b"\nendobj\n");
        }
    }
    let xref_pos = out.len();
    writeln!(out_str_adapter(&mut out), "xref\n0 {}", offsets.len() + 1)?;
    out.extend_from_slice(b"0000000000 65535 f \n");
    for offset in &offsets {
        out.extend_from_slice(format!("{offset:010} 00000 n \n").as_bytes());
    }
    out.extend_from_slice(
        format!(
            "trailer\n<< /Size {} /Root 1 0 R >>\nstartxref\n{}\n%%EOF\n",
            offsets.len() + 1,
            xref_pos
        )
        .as_bytes(),
    );
    Ok(out)
}

/// Build an N-page transparent page-number overlay PDF.
/// `position`: `"bottom-center"`, `"bottom-right"`, `"bottom-left"`, `"top-center"`, `"top-right"`.
/// Build a full-page solid colour underlay PDF matching each page size.
pub fn background_pdf(sizes: &[(f64, f64)], rgb: [f64; 3], opacity: f64) -> Result<Vec<u8>> {
    if sizes.is_empty() || sizes.len() > 20_000 {
        return Err("Unsupported page count".into());
    }
    let alpha = opacity.clamp(0.05, 1.0);
    let mut objects: Vec<Vec<u8>> = Vec::with_capacity(2 + sizes.len() * 2);
    objects.push(b"<< /Type /Catalog /Pages 2 0 R >>".to_vec());
    objects.push(Vec::new());
    let mut kids = Vec::with_capacity(sizes.len());
    for &(w, h) in sizes {
        if !w.is_finite() || !h.is_finite() || w < 10.0 || h < 10.0 {
            return Err("Invalid page dimensions".into());
        }
        let page_num = objects.len() + 1;
        let content_num = page_num + 1;
        let content = format!(
            "q /GS1 gs {:.3} {:.3} {:.3} rg 0 0 {w:.2} {h:.2} re f Q\n",
            rgb[0].clamp(0.0, 1.0),
            rgb[1].clamp(0.0, 1.0),
            rgb[2].clamp(0.0, 1.0)
        );
        objects.push(
            format!("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 {w:.2} {h:.2}] /Resources << /ExtGState << /GS1 3 0 R >> >> /Contents {content_num} 0 R >>")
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
        kids.push(format!("{page_num} 0 R"));
    }
    // Object 3 is the shared ExtGState, so insert it after the placeholder placement.
    objects.insert(
        2,
        format!("<< /Type /ExtGState /ca {alpha:.3} /CA {alpha:.3} >>").into_bytes(),
    );
    // Page and content object numbers above assumed the ExtGState occupied object 3,
    // so rebuild page kids with corrected numbering after insertion.
    let mut fixed = vec![objects[0].clone(), Vec::new(), objects[2].clone()];
    let mut fixed_kids = Vec::new();
    let mut src = 3;
    for _ in 0..sizes.len() {
        let page_num = fixed.len() + 1;
        let content_num = page_num + 1;
        let page =
            String::from_utf8_lossy(&objects[src + 1]).replacen("/Contents ", "/Contents ", 1);
        let _ = page;
        let page_obj = String::from_utf8_lossy(&objects[src]);
        let content_obj = objects[src + 1].clone();
        let mut page_bytes = page_obj.to_string();
        // Rewrite the content reference and page object number cleanly.
        if let Some(pos) = page_bytes.find("/Contents ") {
            let after = &page_bytes[pos + 10..];
            if let Some(space) = after.find(' ') {
                let end = pos + 10 + space;
                page_bytes.replace_range(pos + 10..end, &content_num.to_string());
            }
        }
        fixed.push(page_bytes.into_bytes());
        fixed.push(content_obj);
        fixed_kids.push(format!("{page_num} 0 R"));
        src += 2;
    }
    fixed[1] = format!(
        "<< /Type /Pages /Kids [{}] /Count {} >>",
        fixed_kids.join(" "),
        sizes.len()
    )
    .into_bytes();
    Ok(assemble_pdf(fixed))
}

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
        let wm = watermark_pdf(
            "CONFIDENTIAL (Draft)",
            612.0,
            792.0,
            0.22,
            42.0,
            [0.5, 0.1, 0.1],
        )
        .unwrap();
        let text = String::from_utf8_lossy(&wm);
        assert!(text.starts_with("%PDF-1.4\n"));
        assert!(text.contains("CONFIDENTIAL \\(Draft\\)"));
        assert!(text.contains("%%EOF"));

        let pn = page_numbers_pdf(
            &[(612.0, 792.0), (792.0, 612.0)],
            1,
            "bottom-center",
            "Page ",
            true,
        )
        .unwrap();
        let ptext = String::from_utf8_lossy(&pn);
        assert!(ptext.contains("/Count 2"));
        assert!(ptext.contains("Page 1 / 2"));
        assert!(ptext.contains("Page 2 / 2"));
        assert!(watermark_pdf("", 612.0, 792.0, 0.2, 45.0, [0.0; 3]).is_err());
    }
}
