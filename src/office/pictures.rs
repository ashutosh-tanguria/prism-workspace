use super::*;
use base64::{Engine, engine::general_purpose::STANDARD};
use image::{ImageFormat, ImageReader, Limits, RgbaImage};
use std::io::Cursor;

pub(super) fn read(
    pkg: &mut Package,
    deck: Node,
    slide: Node,
    rels: &Links,
    mut budget: usize,
    templates: &slide_layout::Templates,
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
    let mut frames = HashMap::new();
    for pic in slide
        .descendants()
        .filter(|n| {
            named(*n, "pic")
                || named(*n, "sp")
                || named(*n, "cxnSp")
                || named(*n, "graphicFrame")
        })
    {
        let Some(mut layer) = templates.frame(rels, pic, sx, sy) else {
            continue;
        };
        let (group, equation) = slides::shape_meta(pic);
        if let Some(group) = group {
            layer["group"] = group.into();
        }
        if equation {
            layer["equation"] = 1.into();
        }
        if named(pic, "graphicFrame") {
            if layers.len() < 64 && (slide_table::read(pic, &mut layer)? || slide_chart::read(pkg,rels,pic,&mut layer)?) {
                layers.push(layer);
                excluded.insert(pic.id());
            }
            continue;
        }
        if named(pic, "cxnSp") {
            if layers.len() >= 64 {
                return Err("Too many slide objects".into());
            }
            layer["type"] = 5.into();
            layer["text"] = "".into();
            layer["route"] = slides::connector_route(pic).unwrap_or(0).into();
            apply_line(pic, &mut layer);
            layers.push(layer);
            continue;
        }
        let kind = slides::shape_type(pic);
        if kind.is_none() && !named(pic, "pic") {
            if !slides::body_frame(pic)
                && !pic.descendants().any(|x| named(x, "ph"))
                && let Some(shape) = slides::shape_preset(pic)
            {
                if layers.len() >= 64 {
                    return Err("Too many slide objects".into());
                }
                if shape == "line" {
                    layer["type"] = 5.into();
                    layer["text"] = "".into();
                    layer["route"] = slides::connector_route(pic).unwrap_or(0).into();
                    apply_line(pic, &mut layer);
                } else {
                    layer["type"] = 6.into();
                    layer["shape"] = shape.into();
                    let text = slides::paragraph_text(pic, 4096)?;
                    if text.is_empty() {
                        layer["text"] = "".into();
                    } else {
                        layer["text"] = text.into();
                        excluded.insert(pic.id());
                    }
                    if layer.get("fill").is_none()
                        && let Some(fill) = pic
                            .children()
                            .find(|x| named(*x, "spPr"))
                            .and_then(|s| solid_color(s))
                    {
                        layer["fill"] = fill.into();
                    }
                    apply_stroke(pic, &mut layer);
                }
                layers.push(layer);
                continue;
            }
            if frames.len() < 64 {
                frames.insert(pic.id(), layer);
            }
            continue;
        }
        if layers.len() >= 64 {
            return Err("Too many slide objects".into());
        }
        if let Some(kind) = kind {
            let text = slides::paragraph_text(pic, 4096)?;
            excluded.insert(pic.id());
            layer["type"] = kind.into();
            layer["text"] = text.into();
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
            let mut image = decode(pkg, path, &mut budget)?;
            image
                .as_object_mut()
                .unwrap()
                .extend(layer.as_object().unwrap().clone());
            layer = image;
        }
        layers.push(layer);
    }
    let mut p = slides::page_data(slide, Value::Array(layers), &excluded, frames)?;
    if p.get("slideBackground").is_none()
        && let Some(bg) = templates.background(rels)
    {
        p["slideBackground"] = bg.into();
    }
    Ok(p)
}

fn solid_hex(n: Node) -> Option<String> {
    let rgb = n
        .children()
        .find(|x| named(*x, "srgbClr"))?
        .attribute("val")?;
    (rgb.len() == 6 && rgb.bytes().all(|b| b.is_ascii_hexdigit())).then(|| format!("#{rgb}"))
}
fn solid_color(n: Node) -> Option<String> {
    solid_hex(n.children().find(|x| named(*x, "solidFill"))?)
}
fn apply_stroke(n: Node, layer: &mut Value) {
    let Some(ln) = n
        .children()
        .find(|x| named(*x, "spPr"))
        .and_then(|x| x.children().find(|x| named(*x, "ln")))
    else {
        return;
    };
    if let Some(color) = solid_color(ln) {
        layer["stroke"] = color.into();
    }
    let width = ln
        .attribute("w")
        .and_then(|v| v.parse::<f64>().ok())
        .map_or(1.0, |v| (v / 12700.0).clamp(0.25, 24.0));
    layer["strokeWidth"] = width.into();
}
fn apply_line(n: Node, layer: &mut Value) {
    apply_stroke(n, layer);
    if let Some(xfrm) = n.descendants().find(|x| named(*x, "xfrm")) {
        if matches!(xfrm.attribute("flipH"), Some("1" | "true")) {
            layer["flipH"] = 1.into();
        }
        if matches!(xfrm.attribute("flipV"), Some("1" | "true")) {
            layer["flipV"] = 1.into();
        }
    }
    let (start, end) = slides::arrows(n);
    if end {
        layer["arrow"] = 1.into();
    }
    if start {
        layer["arrowStart"] = 1.into();
    }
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
    let percent =
        |key: &str, default: f64| l[key].as_f64().unwrap_or(default).clamp(-100., 100.) / 100.;
    let gain = 1. + percent("contrast", 0.);
    let offset = percent("brightness", 0.);
    let mix = percent("gray", 0.);
    let opacity = percent("opacity", 100.);
    for px in data.chunks_exact_mut(4) {
        px.swap(0, 2);
        let a = px[3] as u32;
        if a != 0 {
            for v in &mut px[..3] {
                *v = ((*v as u32 * 255 + a / 2) / a).min(255) as u8
            }
        }
        let gray = 0.299 * px[0] as f64 + 0.587 * px[1] as f64 + 0.114 * px[2] as f64;
        for v in &mut px[..3] {
            let channel = *v as f64 * (1. - mix) + gray * mix;
            *v = ((channel - 127.5) * gain + 255. * (0.5 + offset)).round() as u8;
        }
        px[3] = (px[3] as f64 * opacity).round() as u8;
        if l["fade"].as_f64() == Some(1.) {
            px[3] /= 2
        }
    }
    let mut img = RgbaImage::from_raw(w, h, data).ok_or("Invalid bitmap")?;
    let trim = |key: &str, size: u32| size * (percent(key, 0.) * 100.).round() as u32 / 100;
    let x = trim("leftCrop", w);
    let y = trim("topCrop", h);
    let right = trim("rightCrop", w);
    let bottom = trim("bottomCrop", h);
    if x + right >= w || y + bottom >= h {
        return Err("Invalid crop".into());
    }
    if x + y + right + bottom > 0 {
        img = image::imageops::crop_imm(&img, x, y, w - x - right, h - y - bottom).to_image();
    }
    // The mask uses normalized cropped coordinates, before bitmap orientation.
    if let Some(mask) = l["mask"].as_f64().filter(|v| *v != 0.) {
        if !matches!(mask, 1. | 2. | 3.) {
            return Err("Unknown picture mask".into());
        }
        let (w, h) = img.dimensions();
        for (x, y, pixel) in img.enumerate_pixels_mut() {
            let dx = ((2. * x as f64 + 1.) / w as f64 - 1.).abs();
            let dy = ((2. * y as f64 + 1.) / h as f64 - 1.).abs();
            let inside = match mask as u8 {
                1 => dx * dx + dy * dy <= 1.,
                2 => dx + dy <= 1.,
                _ => (dx - 0.7).max(0.).powi(2) + (dy - 0.7).max(0.).powi(2) <= 0.09,
            };
            if !inside {
                pixel.0 = [0; 4];
            }
        }
    }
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
