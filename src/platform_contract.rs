//! Cross-platform adapter contracts (Windows, macOS, Linux, Android, iOS).
//! Feature-gated hosts implement these traits without leaking OS APIs into
//! core document, search, sync, or rendering engines.
use crate::Result;
use std::path::{Path, PathBuf};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PlatformKind {
    Linux,
    Android,
    Windows,
    MacOs,
    Ios,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PlatformCapabilities {
    pub platform: PlatformKind,
    pub sandboxed_office: bool,
    pub native_pdf_renderer: bool,
    pub camera_scanner: bool,
    pub offline_ocr: bool,
    pub compositor_blur: bool,
    pub hardware_keystore: bool,
    pub atomic_no_replace: bool,
    pub background_sync: bool,
}

impl PlatformCapabilities {
    pub const fn current_portable() -> Self {
        Self {
            platform: if cfg!(target_os = "android") {
                PlatformKind::Android
            } else if cfg!(target_os = "windows") {
                PlatformKind::Windows
            } else if cfg!(target_os = "macos") {
                PlatformKind::MacOs
            } else if cfg!(target_os = "ios") {
                PlatformKind::Ios
            } else {
                PlatformKind::Linux
            },
            sandboxed_office: false,
            native_pdf_renderer: false,
            camera_scanner: cfg!(any(target_os = "android", target_os = "ios")),
            offline_ocr: false,
            compositor_blur: false,
            hardware_keystore: false,
            atomic_no_replace: false,
            background_sync: false,
        }
    }
}

/// Safe filesystem boundary: no symlink traversal, atomic no-clobber publication.
pub trait AtomicFilesystem {
    fn publish_no_replace(&self, staged: &Path, dest: &Path) -> Result<()>;
    fn app_data_dir(&self) -> Result<PathBuf>;
    fn app_cache_dir(&self) -> Result<PathBuf>;
}

/// Trusted executable discovery for optional compatibility tools (qpdf, tesseract, soffice).
pub trait ToolDiscovery {
    fn find_tool(&self, name: &str) -> Option<PathBuf>;
    fn sandbox_available(&self) -> bool;
}

/// Platform credential vault (Secret Service / Keychain / Credential Manager / Android Keystore).
pub trait CredentialVault {
    fn store_secret(&self, service: &str, account: &str, secret: &[u8]) -> Result<()>;
    fn load_secret(&self, service: &str, account: &str) -> Result<Option<Vec<u8>>>;
    fn delete_secret(&self, service: &str, account: &str) -> Result<()>;
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SyncAction {
    UpToDate,
    PushLocal,
    PullRemote,
    KeepBothConflict,
    SkipMissingBoth,
}

/// Three-way hash-based reconciliation matching desktop `prism-wireless` and Pocket `Wireless.kt`.
/// Never silently discards a divergent local or remote edit.
pub fn reconcile_hash(
    baseline: Option<&str>,
    local: Option<&str>,
    remote: Option<&str>,
) -> SyncAction {
    match (baseline, local, remote) {
        (_, None, None) => SyncAction::SkipMissingBoth,
        (_, Some(l), Some(r)) if l == r => SyncAction::UpToDate,
        (Some(b), Some(l), Some(r)) if l == b && r != b => SyncAction::PullRemote,
        (Some(b), Some(l), Some(r)) if r == b && l != b => SyncAction::PushLocal,
        (None, Some(_), None) => SyncAction::PushLocal,
        (None, None, Some(_)) => SyncAction::PullRemote,
        (Some(b), None, Some(r)) if r == b => SyncAction::SkipMissingBoth,
        (Some(b), Some(l), None) if l == b => SyncAction::SkipMissingBoth,
        _ => SyncAction::KeepBothConflict,
    }
}

/// Deterministic conflict sibling filename (matches `Pocket-<hash>` convention).
pub fn conflict_sibling(rel_path: &str, remote_hash: &str) -> String {
    let short: String = remote_hash
        .chars()
        .filter(|c| c.is_ascii_hexdigit())
        .take(8)
        .collect();
    let tag = if short.is_empty() { "copy" } else { &short };
    match rel_path.rsplit_once('.') {
        Some((stem, ext)) if !stem.ends_with('/') && !ext.contains('/') => {
            format!("{stem}.Pocket-{tag}.{ext}")
        }
        _ => format!("{rel_path}.Pocket-{tag}"),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reconcile_preserves_conflicts() {
        assert_eq!(
            reconcile_hash(Some("a"), Some("a"), Some("a")),
            SyncAction::UpToDate
        );
        assert_eq!(
            reconcile_hash(Some("a"), Some("b"), Some("a")),
            SyncAction::PushLocal
        );
        assert_eq!(
            reconcile_hash(Some("a"), Some("a"), Some("c")),
            SyncAction::PullRemote
        );
        assert_eq!(
            reconcile_hash(Some("a"), Some("b"), Some("c")),
            SyncAction::KeepBothConflict
        );
        assert_eq!(
            reconcile_hash(None, Some("b"), Some("c")),
            SyncAction::KeepBothConflict
        );
        assert_eq!(reconcile_hash(None, Some("b"), None), SyncAction::PushLocal);
        assert_eq!(
            reconcile_hash(None, None, Some("c")),
            SyncAction::PullRemote
        );
        assert_eq!(
            reconcile_hash(Some("a"), None, Some("c")),
            SyncAction::KeepBothConflict
        );
        assert_eq!(
            conflict_sibling("Papers/notes.pdf", "deadbeef1234"),
            "Papers/notes.Pocket-deadbeef.pdf"
        );
        assert_eq!(
            conflict_sibling("README", "0123abcd99"),
            "README.Pocket-0123abcd"
        );
    }
}
