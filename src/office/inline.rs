//! Word inline images use page-local markers so editing surrounding text moves the picture.
use super::*;

pub(super) fn document_page(
    w: &mut PackageWriter,
    p: &Value,
    value: &str,
    media: &mut HashMap<Vec<u8>, usize>,
    rels: &mut String,
    serial: &mut usize,
) -> Result<String> {
    let mut drawings = HashMap::new();
    for layer in p["layers"].as_array().ok_or("Missing document layers")? {
        let Some(anchor) = layer["inline"].as_f64() else {
            return Err("Floating layers require PDF or PRISM export".into());
        };
        if !(1.0..=64.0).contains(&anchor)
            || anchor.fract() != 0.
            || layer["type"].as_f64() != Some(4.)
        {
            return Err("Invalid picture anchor".into());
        }
        let marker = format!("[[image:{anchor}]]");
        if !value.contains(&marker) {
            continue;
        }
        let bytes = pictures::png(layer)?;
        let id = if let Some(id) = media.get(&bytes) {
            *id
        } else {
            let id = media.len() + 1;
            w.zip.start_file(
                format!("word/media/image{id}.png"),
                SimpleFileOptions::default().compression_method(zip::CompressionMethod::Stored),
            )?;
            w.zip.write_all(&bytes)?;
            media.insert(bytes, id);
            *rels += &link(id + 1, "image", &format!("media/image{id}.png"));
            id
        };
        let emu = |key: &str| -> Result<u64> {
            Ok((layer[key]
                .as_f64()
                .filter(|v| (1.0..=1600.).contains(v))
                .ok_or("Invalid picture size")?
                * 12700.)
                .round() as u64)
        };
        if drawings
            .insert(marker, (id + 1, emu("w")?, emu("h")?))
            .is_some()
        {
            return Err("Duplicate inline picture key".into());
        }
    }
    let mut out = String::new();
    for line in value.split('\n') {
        let paragraph = super::word::paragraph(line);
        // Split only text contents. Markers cannot introduce markup or attributes.
        let mut rest = paragraph.as_str();
        while let Some(start) = rest.find("[[image:") {
            let Some(end) = rest[start..].find("]]").map(|n| start + n + 2) else {
                break;
            };
            let Some(&(rid, cx, cy)) = drawings.get(&rest[start..end]) else {
                out += &rest[..start + 2];
                rest = &rest[start + 2..];
                continue;
            };
            *serial += 1;
            if *serial > 6400 {
                return Err("Too many drawing instances".into());
            }
            let id = *serial;
            out += &rest[..start];
            out += &format!(
                r#"</w:t><w:drawing><wp:inline><wp:extent cx="{cx}" cy="{cy}"/><wp:docPr id="{id}" name="Picture {id}"/><a:graphic><a:graphicData uri="{NS}/drawingml/2006/picture"><pic:pic><pic:nvPicPr><pic:cNvPr id="{id}" name="Picture {id}"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed="rId{rid}"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="{cx}" cy="{cy}"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing><w:t xml:space="preserve">"#
            );
            rest = &rest[end..];
        }
        out += rest;
    }
    Ok(out)
}
