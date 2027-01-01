//! Transfer a single board and its linked regular files without exporting host paths.
use crate::{Result, platform};
use serde_json::{Value, json};
use std::{
    collections::{HashMap, HashSet},
    fs::{self, File},
    io::{self, Read, Write},
    path::Path,
};
use zip::{ZipArchive, ZipWriter, write::SimpleFileOptions};

const MAX_JSON: u64 = 8 << 20;
const MAX_DATA: u64 = 440 << 20;

fn validate(board: &Value) -> Result<()> {
    if board["prismVersion"].as_u64() != Some(1) {
        return Err("Unknown Space version".into());
    }
    let nodes = board["nodes"].as_array().ok_or("Missing cards")?;
    let edges = board["edges"].as_array().ok_or("Missing connectors")?;
    if nodes.len() > 2048 || edges.len() > 4096 {
        return Err("Space exceeds transfer limits".into());
    }
    let mut ids = HashSet::new();
    for n in nodes {
        let id = n["id"].as_str().ok_or("Missing card id")?;
        if id.is_empty() || id.len() > 128 || !ids.insert(id) {
            return Err("Invalid or duplicate card".into());
        }
        for key in ["x", "y", "width", "height"] {
            let v = n[key].as_f64().ok_or("Invalid card coordinates")?;
            if !v.is_finite()
                || v.abs() > 1e7
                || (matches!(key, "width" | "height") && !(1.0..=10000.0).contains(&v))
            {
                return Err("Card geometry outside supported bounds".into());
            }
        }
        match n["type"].as_str() {
            Some("text")
                if n["text"].as_str().is_some_and(|s| s.len() <= 65536)
                    && n.get("file").is_none() => {}
            Some("file") if n["file"].is_string() && n.get("prismInk").is_none() => {}
            _ => return Err("Unsupported card type".into()),
        }
        if let Some(v) = n.get("prismInk") {
            let pts = v.as_array().ok_or("Invalid stroke")?;
            if !(2..=65536).contains(&pts.len())
                || pts.len() % 2 != 0
                || pts
                    .iter()
                    .any(|v| !v.as_f64().is_some_and(|p| p.abs() <= 1e7))
            {
                return Err("Invalid stroke".into());
            }
        }
    }
    for edge in edges {
        for key in ["fromNode", "toNode"] {
            if !ids.contains(edge[key].as_str().ok_or("Missing connector endpoint")?) {
                return Err("Disconnected card".into());
            }
        }
    }
    if let Some(subs) = board.get("subBoards") {
        let map = subs.as_object().ok_or("Invalid nested subBoards")?;
        if map.len() > 32 {
            return Err("Too many nested sub-boards".into());
        }
        for (k, child) in map {
            if k.is_empty() || k.len() > 256 || child.get("subBoards").is_some() {
                return Err("Invalid nested sub-board".into());
            }
            validate(child)?;
        }
    }
    Ok(())
}

fn entry_name(key: &str) -> Result<&str> {
    let mut components = key.split('/');
    if components.next() != Some("assets") {
        return Err("Expected embedded file".into());
    }
    let name = components.next().ok_or("Missing asset name")?;
    if components.next().is_some()
        || name.is_empty()
        || name.len() > 240
        || name.starts_with('.')
        || name.contains(['\\', ':'])
        || name.chars().any(char::is_control)
    {
        return Err("Unsafe asset name".into());
    }
    Ok(name)
}

pub fn pack(snapshot: &Path, dest: &Path) -> Result<()> {
    if snapshot.metadata()?.len() > MAX_JSON {
        return Err("Space metadata too large".into());
    }
    let mut board: Value = serde_json::from_reader(File::open(snapshot)?)?;
    validate(&board)?;
    let mut zip = ZipWriter::new(File::create_new(dest)?);
    let mut files = HashMap::<String, String>::new();
    let mut left = MAX_DATA;
    for n in board["nodes"].as_array_mut().unwrap() {
        let Some(path) = n["file"].as_str() else {
            continue;
        };
        if let Some(key) = files.get(path) {
            n["file"] = json!(key);
            continue;
        }
        let source = Path::new(path);
        let mut file = platform::open_source(source)?;
        let before = file.metadata()?;
        if !before.is_file() || before.len() > left {
            return Err("Select regular files totalling at most 440 MiB".into());
        }
        let key = format!(
            "assets/{}-{}",
            files.len(),
            source
                .file_name()
                .and_then(|v| v.to_str())
                .ok_or("Invalid asset name")?
        );
        entry_name(&key)?;
        zip.start_file(&key, SimpleFileOptions::default())?;
        let size = io::copy(&mut (&mut file).take(left + 1), &mut zip)?;
        if size != before.len() || before.modified()? != file.metadata()?.modified()? {
            return Err("Resource changed during export".into());
        }
        left -= size;
        files.insert(path.into(), key.clone());
        n["file"] = json!(key);
    }
    let bytes = serde_json::to_vec(&board)?;
    if bytes.len() as u64 > MAX_JSON {
        return Err("Space metadata too large".into());
    }
    zip.start_file("space.json", SimpleFileOptions::default())?;
    zip.write_all(&bytes)?;
    zip.finish()?.sync_all()?;
    Ok(())
}

pub fn unpack(source: &Path, staged: &Path, dest: &Path) -> Result<()> {
    if source.metadata()?.len() > 512 << 20 {
        return Err("Space bundle too large".into());
    }
    let mut zip = ZipArchive::new(File::open(source)?)?;
    if zip.len() > 2049 {
        return Err("Too many Space files".into());
    }
    let mut keys = HashSet::new();
    for i in 0..zip.len() {
        let file = zip.by_index_raw(i)?;
        let name = file.name()?;
        if name != "space.json" {
            entry_name(&name)?;
        }
        if !keys.insert(name.into_owned()) || file.is_symlink() {
            return Err("Invalid Space entry".into());
        }
    }
    let mut bytes = Vec::new();
    zip.by_name("space.json")?
        .take(MAX_JSON + 1)
        .read_to_end(&mut bytes)?;
    if bytes.len() as u64 > MAX_JSON {
        return Err("Space metadata too large".into());
    }
    let mut board: Value = serde_json::from_slice(&bytes)?;
    validate(&board)?;
    fs::create_dir(staged)?;
    let mut left = MAX_DATA;
    let mut written = HashSet::new();
    for n in board["nodes"].as_array_mut().unwrap() {
        let Some(key) = n["file"].as_str() else {
            continue;
        };
        let name = entry_name(key)?;
        if written.insert(name.to_owned()) {
            let file = zip.by_name(key)?;
            let mut target = File::create_new(staged.join(name))?;
            let size = io::copy(&mut file.take(left + 1), &mut target)?;
            left = left.checked_sub(size).ok_or("Space expansion limit")?;
            target.sync_all()?;
        }
        n["file"] = json!(dest.join(name));
    }
    if written.len() + 1 != keys.len() {
        return Err("Unreferenced Space asset".into());
    }
    let mut out = File::create_new(staged.join("space.json"))?;
    serde_json::to_writer(&mut out, &board)?;
    out.sync_all()?;
    Ok(())
}
