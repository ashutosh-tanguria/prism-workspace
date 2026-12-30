# PRISM — Velocity 2 / Refinement

This is an incremental source update on top of the supplied Velocity ZIP, not a production release. It preserves the existing native architecture, GPL license, canonical icon, project formats and existing networking implementation. No remote publication, installation or user data changes have been performed.

| Area | Changes in this iteration | Evidence |
|---|---|---|
| Task scheduler | Stable job priorities, one background slot within the two-worker pool, owner-scoped cancellation | Independent scheduler admission tests passed; integration pending |
| Continuous PDF | Track requested versus decoded resolution, avoid evicting pending entries, clear abandoned requests, preserve page on geometry arrival, defer render scheduling during pinch | Source change; geometry tests passed; GTK interaction pending |
| Page navigator | Previous/next 12-page groups, direct page input, bounded thumbnails, cancel obsolete thumbnail requests | Source change; GTK tests pending |
| Spaces | Lazy 32-entry cache, PDF and image previews, optional isolated Office first-page preview, compact legacy cards, viewport-scoped requests, corrected drop coordinate mapping, cursor-centered zoom | Source change; all native integration pending |
| Motion | Frame-clock sidebar indicator, leading/trailing edges move at different rates, retargeting, existing stack transitions and motion preference | C interpolation tests passed; actual visual behavior pending |
| Persistence | Bound both undo/redo snapshot queues, avoid repeated SQLite preference lookup in canvas paint, handle statement prepare failures | Source change; native persistence/benchmark tests pending |
| Android | Lazy continuous PDF preview, page-group navigation, per-page Pure and ink entry, background page rendering, result publication after cancellation-safe load, stricter transform input validation | Kotlin standalone geometry tests passed; Compose compilation and phone tests pending |
| Open source | Clean Android CI with pinned Gradle, new standalone regression runner, desktop package version from Cargo and no stale APK in fresh desktop checksums | Syntax/YAML validation; CI and packaging execution pending |

## Verified here

- `bash tests/refinement`: C scheduler, elastic motion and page geometry checks PASS; standalone Kotlin transform checks PASS.
- Shell syntax checks for native, Android, packaging and regression scripts PASS.
- Python source and workflow YAML parsing PASS (syntax only).
- Original license, official SVG and Rust Connect protocol bytes unchanged.
- ZIP integrity and full file preservation checked during packaging.

The environment has GCC, Kotlin/JDK and Python but lacks Cargo/rustc, GTK4 and GtkSourceView development SDKs, Android SDK/Gradle and a connected device. No new native application build, real frame-time measurement, DEB/APK, Android runtime verification or GitHub release is claimed. Old baseline measurements in BENCHMARKS.md do not measure this source update.

## Integration gates

1. Extract into a temporary directory and diff against the actual local Git repository. Use a review branch. Preserve `.git`, `.dev`, signing credentials, installed binaries and user state. This archive does not include Git history.
2. Build the native application: `cargo fmt`, `cargo build --locked`, `bash tests/refinement`, `bash tests/genesis`, and the existing workflows/index/connect regression suites as documented. Run tests with the same target binary and dependencies. Fix any compile and runtime regressions before proceeding.
3. Verify desktop on actual GNOME/Wayland: PDF continuous scrolling, arrows, direct page jump, pinch/zoom, search, annotations, Pure/Focus, mixed page dimensions, long documents, repeated tab close/reopen, missing Office, visible card previews, old Space compatibility, toolbar selection and reduced motion. Profile UI latency, peak RSS and cache behavior with actual files.
4. Run clean Android build and test on authorized physical device: continuous pages, Pure transition, pan/zoom and marks, changing documents rapidly, rotation, permission loss, transfer regression. No data clear or signing-key changes without approval.
5. Check packaged output and release provenance, reconcile PROGRESS.md, make scoped local commits. Do not publish or replace installed PRISM before successful integration.

## Not finished

Persistent/tiled PDF rendering, a global memory budget, full continuous-mode ink, advanced keyboard/focus verification, full Office editing, shared asset store and delta history, Spaces hierarchy and portable bundles, more extensive premium design/motion, complete Android parity, Connect discovery/resume/cross-network transfer and sync, security audit, stable release packaging and GitHub publication. No artificial size inflation or unrelated dependencies were added.
