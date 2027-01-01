//! Bounded, read-only text extraction for legacy binary PowerPoint (.ppt).
//! The compound file and Presentation stream are parsed defensively. No macros,
//! ActiveX, scripts or embedded objects are never executed or extracted.
use super::*;

const CFB_MAX: usize = 64 << 20;
const MAX_SLIDES: usize = 100;
const MAX_TEXT: usize = 2 << 20;
const END: i32 = -1;
const NOT_USED: usize = 0xFFFF_FFFF;

fn le16(b: &[u8], o: usize) -> Option<u16> {
    Some(u16::from_le_bytes([*b.get(o)?, *b.get(o + 1)?]))
}
fn le32(b: &[u8], o: usize) -> Option<u32> {
    Some(u32::from_le_bytes([
        *b.get(o)?,
        *b.get(o + 1)?,
        *b.get(o + 2)?,
        *b.get(o + 3)?,
    ]))
}
fn le64(b: &[u8], o: usize) -> Option<u64> {
    Some(u64::from_le_bytes([
        *b.get(o)?,
        *b.get(o + 1)?,
        *b.get(o + 2)?,
        *b.get(o + 3)?,
        *b.get(o + 4)?,
        *b.get(o + 5)?,
        *b.get(o + 6)?,
        *b.get(o + 7)?,
    ]))
}

struct Compound {
    data: Vec<u8>,
    major: u16,
    sector: usize,
    mini: usize,
    cutoff: u64,
    fat: Vec<i32>,
    minifat: Vec<i32>,
    mini_stream: Vec<u8>,
    entries: Vec<Entry>,
}
struct Entry {
    name: String,
    kind: u8,
    start: i32,
    size: u64,
}

impl Compound {
    fn parse(data: Vec<u8>) -> Result<Self> {
        let sig = [0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1];
        if data.len() < 512 || data.get(..8) != Some(&sig[..]) {
            return Err("Not a legacy presentation".into());
        }
        let get = |o: usize| le16(&data, o).ok_or_else(|| "Truncated compound header".to_owned());
        if get(28)? != 0xFFFE {
            return Err("Unsupported byte order".into());
        }
        let major = get(26)?;
        if major != 3 && major != 4 {
            return Err("Unsupported compound version".into());
        }
        let shift = get(30)?;
        if shift != 9 && shift != 12 {
            return Err("Unsupported sector size".into());
        }
        let sector = 1usize << shift;
        if get(32)? != 6 {
            return Err("Unsupported mini sector size".into());
        }
        let mini = 1usize << 6;
        let u32_at = |o: usize| le32(&data, o).ok_or_else(|| "Truncated header".to_owned());
        let minifat_count = u32_at(64)? as usize;
        if minifat_count > 65_536 {
            return Err("Invalid mini allocation table".into());
        }
        let fat_count = u32_at(44)? as usize;
        if !(1..=65_536).contains(&fat_count) {
            return Err("Invalid allocation table".into());
        }
        let first_dir = u32_at(48)? as i32;
        let first_minifat = u32_at(60)? as i32;
        let first_difat = u32_at(68)? as i32;
        let difat_count = u32_at(72)? as usize;
        if difat_count > 65_536 {
            return Err("Invalid DIFAT count".into());
        }
        let mut fat_sectors: Vec<usize> = Vec::new();
        for i in 0..109 {
            let s = u32_at(76 + i * 4)? as usize;
            if s != NOT_USED {
                fat_sectors.push(s);
            }
        }
        let mut difat = first_difat;
        let mut seen_difat = HashSet::new();
        let mut walked = 0usize;
        while difat >= 0 && walked < difat_count {
            walked += 1;
            if !seen_difat.insert(difat) {
                return Err("DIFAT cycle".into());
            }
            let sec = read_sector(&data, sector, difat)?;
            let slots = sector / 4;
            for i in 0..slots.saturating_sub(1) {
                let s = le32(&sec, i * 4).ok_or("Short DIFAT sector")? as usize;
                if s != NOT_USED {
                    fat_sectors.push(s);
                }
            }
            difat = le32(&sec, (slots - 1) * 4).ok_or("Short DIFAT sector")? as i32;
        }
        if fat_sectors.len() < fat_count {
            return Err("Truncated allocation table".into());
        }
        let mut fat = Vec::with_capacity(fat_count * (sector / 4));
        for &id in fat_sectors.iter().take(fat_count) {
            let sec = read_sector(&data, sector, id as i32)?;
            for j in 0..sector / 4 {
                fat.push(le32(&sec, j * 4).ok_or("Short FAT sector")? as i32);
            }
        }
        let mut minifat = Vec::new();
        let mut mf = first_minifat;
        let mut seen_mf = HashSet::new();
        let mut mf_walked = 0usize;
        let limit = if minifat_count == 0 { 0 } else { 65_536 };
        while mf >= 0 && mf_walked < limit.max(minifat_count) {
            mf_walked += 1;
            if !seen_mf.insert(mf) {
                return Err("Mini allocation cycle".into());
            }
            let sec = read_sector(&data, sector, mf)?;
            for j in 0..sector / 4 {
                minifat.push(le32(&sec, j * 4).ok_or("Short mini FAT")? as i32);
            }
            mf = fat.get(mf as usize).copied().unwrap_or(END);
        }
        let dir = read_chain(&data, sector, &fat, first_dir, usize::MAX)?;
        let mut entries = Vec::new();
        let mut root: Option<Entry> = None;
        for off in (0..dir.len().saturating_sub(127)).step_by(128) {
            let kind = dir[off + 66];
            if !matches!(kind, 1 | 2 | 5) {
                continue;
            }
            let name_len = le16(&dir, off + 64).ok_or("Short directory")? as usize;
            if !(2..=64).contains(&name_len) || name_len % 2 != 0 {
                return Err("Invalid directory name".into());
            }
            let units: Vec<u16> = (0..(name_len - 2) / 2)
                .map(|i| le16(&dir, off + i * 2).unwrap_or(0))
                .collect();
            let name = String::from_utf16_lossy(&units);
            let start = le32(&dir, off + 116).ok_or("Short directory")? as i32;
            let size = if major == 3 {
                le32(&dir, off + 120).ok_or("Short directory")? as u64
            } else {
                le64(&dir, off + 120).ok_or("Short directory")? >> 0
            };
            if size > CFB_MAX as u64 {
                return Err("Compound stream too large".into());
            }
            let entry = Entry {
                name,
                kind,
                start,
                size,
            };
            if kind == 5 {
                root = Some(Entry {
                    name: entry.name.clone(),
                    kind,
                    start,
                    size,
                });
            }
            entries.push(entry);
        }
        if entries.is_empty() {
            return Err("Missing compound directory".into());
        }
        let root = root.unwrap_or(Entry {
            name: String::new(),
            kind: 5,
            start: entries[0].start,
            size: entries[0].size,
        });
        let mini_stream = if root.size > 0 {
            read_chain(&data, sector, &fat, root.start, root.size as usize)?
        } else {
            Vec::new()
        };
        let cutoff = u32_at(56)? as u64;
        Ok(Self {
            data,
            major,
            sector,
            mini,
            cutoff,
            fat,
            minifat,
            mini_stream,
            entries,
        })
    }

    fn stream(&self, name: &str) -> Result<Vec<u8>> {
        let entry = self
            .entries
            .iter()
            .find(|e| e.kind == 2 && e.name.eq_ignore_ascii_case(name))
            .ok_or("Missing presentation stream")?;
        if entry.size == 0 || entry.size > CFB_MAX as u64 {
            return Err("Invalid presentation stream size".into());
        }
        let size = entry.size as usize;
        if entry.size < self.cutoff {
            let mut out = vec![0u8; size];
            let mut seen = HashSet::new();
            let mut id = entry.start;
            let mut pos = 0usize;
            while pos < size && id >= 0 {
                if !seen.insert(id) || seen.len() > 131_072 {
                    return Err("Mini allocation cycle".into());
                }
                let start = (id as usize)
                    .checked_mul(self.mini)
                    .ok_or("Mini sector overflow")?;
                if start >= self.mini_stream.len() {
                    return Err("Invalid mini sector".into());
                }
                let n = self
                    .mini
                    .min(size - pos)
                    .min(self.mini_stream.len() - start);
                out[pos..pos + n].copy_from_slice(&self.mini_stream[start..start + n]);
                pos += n;
                id = self.minifat.get(id as usize).copied().unwrap_or(END);
            }
            if pos != size {
                return Err("Truncated mini stream".into());
            }
            return Ok(out);
        }
        let mut out = read_chain(&self.data, self.sector, &self.fat, entry.start, size)?;
        out.truncate(size);
        Ok(out)
    }
}

fn read_sector(data: &[u8], sector: usize, id: i32) -> Result<Vec<u8>> {
    if id < 0 {
        return Err("Invalid sector index".into());
    }
    let start = (id as usize)
        .checked_add(1)
        .and_then(|v| v.checked_mul(sector))
        .ok_or("Sector offset overflow")?;
    if start >= data.len() {
        return Err("Invalid sector".into());
    }
    let mut out = vec![0u8; sector];
    let end = (start + sector).min(data.len());
    out[..end - start].copy_from_slice(&data[start..end]);
    Ok(out)
}

fn read_chain(
    data: &[u8],
    sector: usize,
    table: &[i32],
    start: i32,
    limit: usize,
) -> Result<Vec<u8>> {
    let mut out = Vec::new();
    let mut seen = HashSet::new();
    let mut id = start;
    while id >= 0 {
        if !seen.insert(id) || out.len() / sector > 131_072 {
            return Err("Allocation cycle".into());
        }
        out.extend_from_slice(&read_sector(data, sector, id)?);
        if out.len() >= limit {
            break;
        }
        id = table.get(id as usize).copied().unwrap_or(END);
    }
    if start >= 0 && out.len() < limit && limit != usize::MAX {
        return Err("Short stream".into());
    }
    if start < 0 && limit != usize::MAX && limit > 0 {
        return Err("Missing stream start".into());
    }
    Ok(out)
}

fn decode_utf16(bytes: &[u8]) -> String {
    let units: Vec<u16> = bytes
        .chunks_exact(2)
        .map(|c| u16::from_le_bytes([c[0], c[1]]))
        .collect();
    String::from_utf16_lossy(&units)
}
fn decode_latin1(bytes: &[u8]) -> String {
    bytes.iter().map(|&b| b as char).collect()
}

fn slide_texts(bytes: &[u8]) -> Result<Vec<String>> {
    let mut slides: Vec<String> = Vec::new();
    let mut total = 0usize;
    fn add_text(slides: &mut Vec<String>, total: &mut usize, text: &str) -> Result<()> {
        if slides.is_empty() {
            slides.push(String::new());
        }
        let mut clean = String::new();
        for ch in text.chars() {
            let ch = if ch == '\r' || ch == '\u{000B}' {
                '\n'
            } else {
                ch
            };
            if ch == '\n' || ch == '\t' || ch >= ' ' {
                clean.push(ch);
            }
            if clean.chars().count() >= 16_384 {
                break;
            }
        }
        let trimmed = clean.trim();
        if trimmed.is_empty() {
            return Ok(());
        }
        *total = total
            .checked_add(trimmed.len())
            .ok_or("Legacy presentation text is too large")?;
        if *total > MAX_TEXT {
            return Err("Legacy presentation text is too large".into());
        }
        let current = slides.last_mut().unwrap();
        if !current.is_empty() {
            current.push('\n');
        }
        current.push_str(trimmed);
        Ok(())
    }
    #[allow(clippy::too_many_arguments)]
    fn walk(
        bytes: &[u8],
        start: usize,
        end: usize,
        depth: usize,
        inside: bool,
        slides: &mut Vec<String>,
        total: &mut usize,
    ) -> Result<()> {
        if depth > 24 {
            return Err("Legacy presentation nesting is too deep".into());
        }
        let mut o = start;
        while o + 8 <= end {
            let ver_inst = le16(bytes, o).ok_or("Short record")?;
            let kind = le16(bytes, o + 2).ok_or("Short record")?;
            let len = le32(bytes, o + 4).ok_or("Short record")? as usize;
            let body = o + 8;
            let next = body
                .checked_add(len)
                .filter(|&n| n <= end)
                .ok_or("Invalid presentation record")?;
            let version = ver_inst & 0xF;
            if version == 0xF {
                if kind == 1006 && !inside {
                    if slides.len() >= MAX_SLIDES {
                        return Err("Too many slides".into());
                    }
                    slides.push(String::new());
                    walk(bytes, body, next, depth + 1, true, slides, total)?;
                } else {
                    walk(bytes, body, next, depth + 1, inside, slides, total)?;
                }
            } else if inside {
                match kind {
                    4000 => add_text(
                        slides,
                        total,
                        &decode_utf16(&bytes[body..next.min(body + (len & !1))]),
                    )?,
                    4008 => add_text(slides, total, &decode_latin1(&bytes[body..next]))?,
                    _ => {}
                }
            }
            o = next;
        }
        Ok(())
    }
    walk(bytes, 0, bytes.len(), 0, false, &mut slides, &mut total)?;
    let mut texts: Vec<String> = slides
        .into_iter()
        .filter(|s| !s.trim().is_empty())
        .collect();
    if texts.is_empty() {
        texts.push(String::new());
    }
    Ok(texts)
}

pub(super) fn import(input: &Path, output: &Path) -> Result<()> {
    let data = std::fs::read(input)?;
    if data.len() > 32 << 20 {
        return Err("32 MiB Office input limit".into());
    }
    let compound = Compound::parse(data)?;
    let _ = (compound.major, compound.sector); // validated during parse
    let stream = compound.stream("PowerPoint Document")?;
    let texts = slide_texts(&stream)?;
    let mut pages = Vec::new();
    for (i, text) in texts.iter().take(MAX_SLIDES).enumerate() {
        let mut lines: Vec<&str> = text.lines().collect();
        if lines.is_empty() {
            lines.push("");
        }
        let mut body = String::new();
        if i == 0 && text.is_empty() {
            body.push_str("(No readable text on this slide)");
        } else {
            body.push_str("# ");
            body.push_str(lines[0]);
            for line in &lines[1..] {
                body.push('\n');
                body.push_str(line);
            }
        }
        while body.len() > 65_536 {
            let mut cut = 65_536;
            while !body.is_char_boundary(cut) {
                cut -= 1;
            }
            body.truncate(cut);
        }
        pages.push(page(&body));
    }
    if pages.len() > MAX_SLIDES {
        pages.truncate(MAX_SLIDES);
    }
    let project = json!({"prism":1,"kind":1,"layout":2,"pages":pages});
    std::fs::write(output, serde_json::to_vec(&project)?)?;
    Ok(())
}
