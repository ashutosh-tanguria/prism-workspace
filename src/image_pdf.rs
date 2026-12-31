//! Independent PDF 1.4 image pages, with lossless pixels and optional soft masks.
use crate::Result;
use flate2::{Compression, write::ZlibEncoder};
use image::{ImageReader, Limits};
use std::{
    fs::File,
    io::{BufWriter, Seek, Write},
    path::Path,
};

struct Document {
    out: BufWriter<File>,
    offsets: Vec<u64>,
}
impl Document {
    fn object(&mut self, body: &str, stream: Option<&[u8]>) -> Result<usize> {
        let pos = self.out.stream_position()?;
        if pos > 512 << 20 {
            return Err("Image PDF exceeds output limit".into());
        }
        self.offsets.push(pos);
        let id = self.offsets.len();
        writeln!(self.out, "{id} 0 obj")?;
        if let Some(data) = stream {
            writeln!(self.out, "<< {body} /Length {} >>\nstream", data.len())?;
            self.out.write_all(data)?;
            writeln!(self.out, "\nendstream")?;
        } else {
            writeln!(self.out, "<< {body} >>")?;
        }
        writeln!(self.out, "endobj")?;
        Ok(id)
    }
    fn image(&mut self, w: u32, h: u32, pixels: &[u8], color: &str, mask: &str) -> Result<usize> {
        let mut zip = ZlibEncoder::new(Vec::new(), Compression::default());
        zip.write_all(pixels)?;
        self.object(&format!("/Type /XObject /Subtype /Image /Width {w} /Height {h} /ColorSpace /{color} /BitsPerComponent 8 /Filter /FlateDecode {mask}"),Some(&zip.finish()?))
    }
    fn page(&mut self, path: &Path, budget: &mut u64) -> Result<usize> {
        let mut reader = ImageReader::open(path)?.with_guessed_format()?;
        let mut limits = Limits::default();
        limits.max_image_width = Some(14400);
        limits.max_image_height = Some(14400);
        limits.max_alloc = Some(192 << 20);
        reader.limits(limits);
        let mut decoder = reader.into_decoder()?;
        use image::ImageDecoder;
        let (w, h) = decoder.dimensions();
        let pixels = u64::from(w) * u64::from(h);
        if pixels == 0 || pixels > 32_000_000 {
            return Err("Unsupported page dimensions".into());
        }
        *budget = budget
            .checked_sub(pixels)
            .ok_or("Image PDF exceeds pixel limit")?;
        let orientation = decoder.orientation()?;
        let mut image = image::DynamicImage::from_decoder(decoder)?;
        image.apply_orientation(orientation);
        let (w, h) = (image.width(), image.height());
        let mask = if image.color().has_alpha() {
            let alpha: Vec<_> = image.to_rgba8().pixels().map(|p| p[3]).collect();
            let id = self.image(w, h, &alpha, "DeviceGray", "")?;
            format!("/SMask {id} 0 R")
        } else {
            String::new()
        };
        let id = self.image(w, h, &image.into_rgb8(), "DeviceRGB", &mask)?;
        let cmd = format!("q {w} 0 0 {h} 0 0 cm /Im Do Q");
        let content = self.object("", Some(cmd.as_bytes()))?;
        self.object(&format!("/Type /Page /Parent 2 0 R /MediaBox [0 0 {w} {h}] /Resources << /XObject << /Im {id} 0 R >> >> /Contents {content} 0 R"),None)
    }
}

pub fn write(paths: &[impl AsRef<Path>], staged: &Path) -> Result<()> {
    if !(1..=512).contains(&paths.len()) {
        return Err("Choose 1–512 images".into());
    }
    let mut pdf = Document {
        out: BufWriter::new(File::create(staged)?),
        offsets: Vec::new(),
    };
    pdf.out.write_all(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")?;
    pdf.object("/Type /Catalog /Pages 2 0 R", None)?;
    pdf.offsets.push(0);
    let mut kids = String::new();
    let mut budget = 128_000_000;
    for path in paths {
        let path = path.as_ref();
        let meta = path.metadata()?;
        if !meta.is_file() || meta.len() > 128 << 20 {
            return Err("Select regular images up to 128 MiB".into());
        }
        let id = pdf.page(path, &mut budget)?;
        kids.push_str(&format!("{id} 0 R "));
    }
    pdf.offsets[1] = pdf.out.stream_position()?;
    writeln!(
        pdf.out,
        "2 0 obj\n<< /Type /Pages /Count {} /Kids [{kids}] >>\nendobj",
        paths.len()
    )?;
    let xref = pdf.out.stream_position()?;
    let count = pdf.offsets.len() + 1;
    writeln!(pdf.out, "xref\n0 {count}\n0000000000 65535 f ")?;
    for pos in pdf.offsets {
        writeln!(pdf.out, "{pos:010} 00000 n ")?;
    }
    writeln!(
        pdf.out,
        "trailer\n<< /Size {count} /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF"
    )?;
    pdf.out.flush()?;
    Ok(())
}
