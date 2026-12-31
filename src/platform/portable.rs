//! Per-user locations for the portable desktop conversion host.
use prism::{
    Result,
    platform_contract::{AtomicFilesystem, PlatformCapabilities, PlatformKind},
};
use std::{
    env, fs,
    path::{Path, PathBuf},
};

pub struct Host;
fn variable(key: &str) -> Option<PathBuf> {
    env::var_os(key)
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
}
fn base(cache: bool) -> Result<PathBuf> {
    let home = || variable("HOME").ok_or("Missing absolute home directory");
    match PlatformCapabilities::current_portable().platform {
        PlatformKind::Windows => Ok(variable("LOCALAPPDATA")
            .ok_or("Missing LOCALAPPDATA")?
            .join("PRISM")
            .join(if cache { "Cache" } else { "Data" })),
        PlatformKind::MacOs => Ok(home()?
            .join(if cache {
                "Library/Caches"
            } else {
                "Library/Application Support"
            })
            .join("io.prism.workspace")),
        PlatformKind::Linux => {
            let dir = variable(if cache {
                "XDG_CACHE_HOME"
            } else {
                "XDG_DATA_HOME"
            });
            let path = match dir {
                Some(dir) => dir,
                None => home()?.join(if cache { ".cache" } else { ".local/share" }),
            };
            Ok(path.join("prism"))
        }
        _ => Err("Use the mobile host for sandbox storage".into()),
    }
}
impl AtomicFilesystem for Host {
    fn app_data_dir(&self) -> Result<PathBuf> {
        base(false)
    }
    fn app_cache_dir(&self) -> Result<PathBuf> {
        base(true)
    }
    fn publish_no_replace(&self, staged: &Path, dest: &Path) -> Result<()> {
        if !fs::symlink_metadata(staged)?.is_file() {
            return Err("Expected staged regular file".into());
        }
        fs::hard_link(staged, dest)?;
        Ok(())
    }
}
pub fn open_source(path: &Path) -> Result<fs::File> {
    let meta = fs::symlink_metadata(path)?;
    if !meta.file_type().is_file() {
        return Err("Select a regular file (symlinks rejected)".into());
    }
    Ok(fs::File::open(path)?)
}
pub fn projects() -> Result<PathBuf> {
    let data = Host.app_data_dir()?;
    let dir = data.join("Projects");
    for path in [&data, &dir] {
        let mut create = fs::DirBuilder::new();
        #[cfg(unix)]
        {
            use std::os::unix::fs::DirBuilderExt;
            create.mode(0o700);
        }
        create.recursive(true).create(path)?;
        if !fs::symlink_metadata(path)?.is_dir() {
            return Err("Unsafe library directory".into());
        }
    }
    Ok(dir)
}
