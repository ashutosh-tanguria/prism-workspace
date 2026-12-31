// Materialize a selection before advertising it. PR1 then authenticates and
// verifies the complete archive exactly as it would any single file.
use super::{File, Path, Result, fs, platform};
use zip::{ZipWriter, write::SimpleFileOptions};

pub fn pack(paths: &[String], destination: &Path) -> Result<()> {
    let mut zip = ZipWriter::new(File::create_new(destination)?);
    let mut left = 4096;
    let mut bytes = 0;
    for path in paths {
        let p = Path::new(path);
        visit(
            p,
            p.parent().ok_or("Select an item, not a filesystem root")?,
            &mut zip,
            &mut left,
            &mut bytes,
        )?;
    }
    if left == 4096 {
        return Err("No visible entries selected".into());
    }
    zip.finish()?.sync_all()?;
    Ok(())
}
fn visit(
    path: &Path,
    base: &Path,
    zip: &mut ZipWriter<File>,
    left: &mut usize,
    bytes: &mut u64,
) -> Result<()> {
    let rel = path.strip_prefix(base)?;
    let name = rel.to_str().ok_or("Non-UTF8 filename")?;
    if rel.components().count() > 24
        || name.contains('\\')
        || name.chars().any(char::is_control)
        || rel
            .components()
            .any(|x| !matches!(x, std::path::Component::Normal(_)))
    {
        return Err("Invalid archive path".into());
    }
    if path
        .file_name()
        .is_some_and(|v| v.as_encoded_bytes().starts_with(b"."))
    {
        return Ok(());
    }
    *left = left.checked_sub(1).ok_or("4096 entry limit")?;
    let meta = fs::symlink_metadata(path)?;
    let options = SimpleFileOptions::default().compression_method(zip::CompressionMethod::Stored);
    if meta.is_dir() {
        zip.add_directory(format!("{name}/"), options)?;
        for child in fs::read_dir(path)? {
            visit(&child?.path(), base, zip, left, bytes)?
        }
    } else if meta.is_file() {
        let mut f = platform::open_source(path)?;
        *bytes = bytes.checked_add(meta.len()).ok_or("Bundle too large")?;
        if *bytes > 500 << 20 || !f.metadata()?.is_file() {
            return Err("Bundle exceeds 500 MiB or contains a special file".into());
        }
        zip.start_file(name, options)?;
        if std::io::copy(&mut f, zip)? != meta.len() {
            return Err("Source changed during export".into());
        }
    } else {
        return Err("Links and special files cannot be sent in bundles".into());
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn nested_files_and_no_links() {
        let dir = tempfile::tempdir().unwrap();
        let folder = dir.path().join("lecture");
        fs::create_dir(&folder).unwrap();
        fs::write(folder.join("notes"), b"hello").unwrap();
        fs::write(folder.join(".secret"), b"no").unwrap();
        let paths = [folder.to_string_lossy().into_owned()];
        let out = dir.path().join("out.zip");
        pack(&paths, &out).unwrap();
        let mut z = zip::ZipArchive::new(File::open(out).unwrap()).unwrap();
        assert_eq!(z.len(), 2);
        assert_eq!(z.by_name("lecture/notes").unwrap().size(), 5);
        std::os::unix::fs::symlink("/tmp", folder.join("link")).unwrap();
        assert!(pack(&paths, &dir.path().join("bad.zip")).is_err());
    }
}
