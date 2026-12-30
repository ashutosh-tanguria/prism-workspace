use super::*;
use base64::{Engine, engine::general_purpose::STANDARD};
use image::{ImageFormat, ImageReader, Limits, RgbaImage};
use std::io::Cursor;

fn scaled(n: Node, key: &str, ratio: f64) -> Result<f64> {
    let v = n
        .attribute(key)
        .ok_or("Missing picture coordinates")?
        .parse::<i64>()? as f64
        * ratio;
    Ok(v)
}
pub(super) fn read(
    pkg: &mut Package,
    deck: Node,
    slide: Node,
    rels: &Links,
    mut budget: usize,
) -> Result<Value> {
    let size = deck.children().find(|n| named(*n, "sldSz"));
    let scale = |k, default: f64| -> Result<f64> {
        let n = size
            .and_then(|s| s.attribute(k))
            .map(str::parse::<u64>)
            .transpose()?
            .map_or(default, |n| n as f64);
        if n == 0.0 {
            return Err("Invalid slide size".into());
        }
        Ok(n)
    };
    let (width, height) = slides::size(slides::layout(deck))?;
    let sx = width as f64 / scale("cx", 12192000.)?;
    let sy = height as f64 / scale("cy", 6858000.)?;
    let mut layers = vec![];
    let mut excluded = HashSet::new();
    for pic in slide
        .descendants()
        .filter(|n| named(*n, "pic") || named(*n, "sp"))
    {
        let kind = slides::shape_type(pic);
        if kind.is_none() && !named(pic, "pic") {
            continue;
        }
        if layers.len() >= 64 {
            return Err("Too many slide objects".into());
        }
        let Some(xfrm) = pic.descendants().find(|n| named(*n, "xfrm")) else {
            continue;
        };
        let Some(off) = xfrm.children().find(|n| named(*n, "off")) else {
            continue;
        };
        let Some(ext) = xfrm.children().find(|n| named(*n, "ext")) else {
            continue;
        };
        let (x, y, w, h) = (
            scaled(off, "x", sx)?,
            scaled(off, "y", sy)?,
            scaled(ext, "cx", sx)?,
            scaled(ext, "cy", sy)?,
        );
        if x.abs() > 1200.
            || y.abs() > 1200.
            || !(1.0..=1600.0).contains(&w)
            || !(1.0..=1600.0).contains(&h)
        {
            continue;
        }
        let mut layer = if let Some(kind) = kind {
            let text = paragraphs(pic, 4096)?;
            excluded.insert(pic.id());
            json!({"type":kind,"text":text})
        } else {
            let Some(id) = pic
                .descendants()
                .find(|n| named(*n, "blip"))
                .and_then(|n| n.attributes().find(|a| a.name() == "embed"))
                .map(|a| a.value())
            else {
                continue;
            };
            let Some((ty, path)) = rels.get(id) else {
                continue;
            };
            if ty != "image" {
                continue;
            }
            decode(pkg, path, &mut budget)?
        };
        layer["x"] = x.into();
        layer["y"] = y.into();
        layer["w"] = w.into();
        layer["h"] = h.into();
        layers.push(layer);
    }
    slides::page_data(slide, Value::Array(layers), &excluded)
}

pub(super) fn decode(pkg: &mut Package, path: &str, budget: &mut usize) -> Result<Value> {
    let f = pkg.zip.by_name(path)?;
    let max = pkg.left.min(8 << 20);
    let mut bytes = vec![];
    if f.size() > max || f.take(max + 1).read_to_end(&mut bytes)? as u64 > max {
        return Err("Image budget exceeded".into());
    }
    pkg.left -= bytes.len() as u64;
    let mut reader = ImageReader::new(Cursor::new(bytes)).with_guessed_format()?;
    if !matches!(reader.format(), Some(ImageFormat::Png | ImageFormat::Jpeg)) {
        return Err("Only embedded PNG and JPEG pictures are supported".into());
    }
    let mut limits = Limits::default();
    limits.max_image_width = Some(4096);
    limits.max_image_height = Some(4096);
    limits.max_alloc = Some(96 << 20);
    reader.limits(limits);
    let img = reader.decode()?;
    pkg.pixels_left = pkg
        .pixels_left
        .checked_sub(u64::from(img.width()) * u64::from(img.height()))
        .ok_or("Office image pixel budget exceeded")?;
    let mut rgba = if img.width().max(img.height()) > 1024 {
        img.thumbnail(1024, 1024)
    } else {
        img
    }
    .into_rgba8();
    let (pw, ph) = rgba.dimensions();
    for px in rgba.pixels_mut() {
        px.0.swap(0, 2);
        let a = px[3] as u16;
        for channel in &mut px.0[..3] {
            *channel = ((*channel as u16 * a + 127) / 255) as u8
        }
    }
    let pixels = STANDARD.encode(rgba.as_raw());
    *budget = budget
        .checked_sub(pixels.len())
        .ok_or("Pictures exceed editable project limit")?;
    Ok(json!({"type":4,"text":"","x":0,"y":0,"pw":pw,"ph":ph,"pixels":pixels}))
}

pub(super) fn png(l: &Value) -> Result<Vec<u8>> {
    let dim = |k: &str| {
        l[k].as_f64()
            .filter(|n| (1.0..=1024.0).contains(n) && n.fract() == 0.)
            .map(|v| v as u32)
            .ok_or("Invalid bitmap dimension")
    };
    let (w, h) = (dim("pw")?, dim("ph")?);
    let mut data = STANDARD.decode(l["pixels"].as_str().ok_or("Missing pixels")?)?;
    if data.len() != w as usize * h as usize * 4 {
        return Err("Bitmap size mismatch".into());
    }
    for px in data.chunks_exact_mut(4) {
        px.swap(0, 2);
        let a = px[3] as u32;
        if a != 0 {
            for v in &mut px[..3] {
                *v = ((*v as u32 * 255 + a / 2) / a).min(255) as u8
            }
        }
        if l["fade"].as_f64() == Some(1.) {
            px[3] /= 2
        }
    }
    let mut img = RgbaImage::from_raw(w, h, data).ok_or("Invalid bitmap")?;
    if l["flip"].as_f64() == Some(1.) {
        image::imageops::flip_horizontal_in_place(&mut img)
    }
    img = match l["rotation"].as_f64().unwrap_or(0.) as u8 {
        1 => image::imageops::rotate90(&img),
        2 => image::imageops::rotate180(&img),
        3 => image::imageops::rotate270(&img),
        _ => img,
    };
    let mut out = Cursor::new(Vec::new());
    img.write_to(&mut out, ImageFormat::Png)?;
    Ok(out.into_inner())
}
