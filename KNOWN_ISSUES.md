# Known issues

For 0.1.1 see [current release limitations](docs/RELEASE-0.1.1.md). Earlier snapshots follow.

## Apex update

See [current gates](PROGRESS.md). Earlier build and Office availability notes below are historical. The repaired sandbox previews the reported presentation. Remaining gaps include external Office dependence, renderer fidelity, failure classification for namespace versus engine startup, and unverified native Wayland gestures.

## Historical issues

Earlier test host lacked Office and FFmpeg; dependency availability must be detected on the target installation. Large text preview capped at 2 MiB. See PROGRESS.md for gate status.

## Handoff
- Xvfb produced transient GTK zero-width warnings on Zen changes. Portal/file chooser integration unverified. Peek return and spreadsheet focus fixes need retest. Earlier sheet screenshot showed formulas after focus loss.
- Authoring is a partial source-and-preview editor. Sheets are 8×20 with chained arithmetic and five range functions. Imported projects are separate copies. Raster artboards lose selectable source content. No verified PDF redaction or certificate signing.
- Search indexing is manual and capped. Connect is one-file LAN only. Historical early-stage status: superseded by prior baseline verification in docs/VERIFICATION.md. New Velocity source has not received full runtime or package verification.

## Velocity validation gates
- Full native compilation and actual GTK/Android execution pending; new callbacks, focus handling, resize/scroll/zoom, file chooser, selection and cancellation need integration tests. Earlier screenshots and benchmarks do not verify these changes.
- Single-page view uses GTK picture/adjustment sizing; exact sub-fit scaling and trackpad/touch gesture behavior must be verified. Android centroid math passed, but Compose gesture arbitration, pen behavior and page switching need physical testing. Velocity 2 adds a lazy continuous preview in the normal Android reader; Pure mode remains page-based. Zoom-aware tile rendering and continuous annotations are not implemented.
- PDF viewing still uses Poppler subprocesses (no persistent native engine), and direct drawing/text-drag selection remains single-page. Rotation geometry is covered by a new pending CLI integration test. Very large documents and high zoom need profiling; the continuous reader accepts metadata for up to 100,000 pages and bounds preview resolution to 2,400 pixels.
- Office missing-engine diagnostics do not install LibreOffice or relax the sandbox. Complex Office authoring, native fallback rendering, actual PPT preview on target host and cross-network Connect remain outstanding.
- Spaces adds a multi-file picker and open badges; Velocity 2 adds lazy PDF/image and optional sandboxed Office card previews; these require runtime verification. Hierarchical groups, relink and portable bundles remain outstanding.
- Velocity 2 adds a frame-clock elastic sidebar selection indicator with tested interpolation math. Actual GTK rendering, focus, reduced-motion and rapid-retarget behavior need testing. Complete premium motion remains pending.
- Debounced Genesis saves can lose the most recent edits on abrupt process death before the 450 ms timer. Existing explicit save and dirty-close protections remain. Large asset history and global memory budgets require a subsequent migration.

## Refinement-specific limitations
- The scheduler reserves capacity from background jobs, not from all possible interactive work. Two active interactive processes can still saturate it. PDF rendering remains subprocess-based. Per-tab and per-board caps are not a global memory budget.
- Thumbnail groups contain 12 pages. Export/reorder selection is scoped to the displayed group; switching groups resets that selection.
- Spaces previews have a bounded cache and one outstanding request per board; Office previews need LibreOffice, Bubblewrap and Poppler. Missing previews retain openable reference cards. Preview loading and cancellation are not hardware-tested.
- Android continuous view uses lazy 1,100-pixel page previews and the existing page-based Pure reader for pinch and ink. It is not a full continuous high-resolution zoom/annotation engine.
- New Android CI has not been executed. The desktop packaging script no longer includes a pre-existing Android APK in the freshly generated desktop checksum list. Separate Android build/signing provenance is required.
