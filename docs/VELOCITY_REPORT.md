# PRISM Velocity — source update and handoff

**Status: engineering source checkpoint, not a production release.** This archive updates the supplied repository in place, preserves its GPL-3.0-or-later license and existing branding, and does not modify any remote repository. No native binary or APK is included.

## What changed

| Area | Source changes | Verification |
|---|---|---|
| Continuous reader | Default continuous mode, independent rotated page ratios, prefix geometry, viewport-based rendering, pixel-based scrolling, explicit page jumps | Pure C geometry tested; GTK integration pending |
| Rendering | 24 cache slots, decoded byte budget target 64 MiB per continuous tab, resolution-aware 190–2400 pixel worker previews, stale viewport cancellation, background pixel conversion and weak-owner delivery | Source implementation; hardware performance and native integration pending |
| Reading and search | Up/down and Page Up/Down navigate pages, left/right naturally ordered adjacent files, scoped focus guards, continuous search jumps and highlights, Ctrl-wheel/gesture handlers | Source implementation; physical interactions pending |
| Android | Fixed viewport transform, pinch centroid, actual fitted-content pan bounds, double-tap wiring and existing normalized ink | Standalone Kotlin transform tests passed; Android compilation/runtime pending |
| Office | Detect standard LibreOffice/soffice and bubblewrap executables; in-viewer retry and friendly failure text; retain sandbox | Source implementation; target-host Office preview pending |
| Spaces | Explicit multi-file picker, type-aware Open badge, single-click badge or double-click card | Native file picker and drag/click integration pending |
| Persistence | Debounced 450 ms Genesis text save with dirty state, existing revision conflict guard and explicit save | Native persistence/close/crash checks pending |
| Motion | GTK stack crossfade follows motion preference and speed | Visual check pending; elastic navigation not yet implemented |
| Contributors | Pinned ZXing default, documented explicit cached-JAR option, independent test runner and CI step | Shell syntax and independent tests passed; Gradle clean build pending |

## Executed validation

- `cc -std=c11 -Wall -Wextra -Werror tests/velocity_geometry.c -lm` and the resulting executable: PASS.
- `kotlinc .../ReaderTransform.kt tests/VelocityGesture.kt -include-runtime` and `java -jar`: PASS.
- `bash tests/velocity`: PASS (both math suites).
- `bash -n tests/velocity scripts/android scripts/package`: PASS.
- `python -m py_compile tests/workflows.py`: PASS (syntax only).
- Local Poppler `pdfinfo` output inspected on a generated mixed-size/rotated PDF to check its geometry format. This does not verify the Rust parser or full converter.
- Full Cargo/GTK/Android execution was not possible: no Cargo/rustc/GTK4/GtkSourceView development SDK, no connected device or Android SDK in this environment; dependency network DNS unavailable. No performance gains, native build success, release artifact size or device behavior are claimed.

## Safe local integration

1. Keep the current local working tree and Git history. Extract this source ZIP into a temporary directory and review a diff on a new branch. Do not overwrite `.git`, `.dev`, user state, or signing files. This ZIP is a complete source tree, not Git history or a patch automatically applied to your installed app.
2. Run `cargo fmt`, `cargo build --locked`, `bash tests/velocity`, `bash tests/genesis`, `python3 tests/workflows.py target/debug/prism`, `python3 tests/index.py target/debug/prism`, and `python3 tests/connect.py target/debug/prism` with the repository's documented development dependencies.
3. Verify mixed-size and rotated PDFs, large PDFs, fast scroll, wheel and pinch zoom, fit/reset, file arrows, editor focus, search highlighting, annotation entry/exit, and saved reading position. Check cache use and frame times with actual documents. Test Office with and without the engine and sandbox. Verify the Space picker and open badge.
4. Run an Android clean build using the documented SDK/Gradle, install the evaluation APK on the authorized physical device, and verify gesture anchoring, pan bounds, drawing, image/PDF page navigation and existing transfer workflows. Do not clear app data.
5. Fix regressions, update PROGRESS.md and measure fresh benchmarks. Only then build new release artifacts. Existing release measurements in the repository belong to the previous baseline.

## Remaining architecture iterations

Persistent PDF rendering worker or direct native Poppler integration; global memory budgets and profiling; fully continuous ink/text selection and Android continuous reader; rich Space thumbnails/groups and portable references; complete elastic motion and premium visual refinement; asynchronous asset-aware persistence and command-based undo; Office interoperability and full authoring; Connect discovery/resume/cross-network transport and selective sync; security, release tags, reproducible DEB/APK builds and publication. These are not included as completed features in this checkpoint.

## Archive preservation

Original source SHA-256: `026ba71772263a2536ea61ebaf299445c1656adbc5157a42c2c0cdedaca331c2`.

All 108 original files are retained; 85 unchanged and 23 modified. 6 new source/test/report files are added.

Modified paths: `.github/workflows/ci.yml`, `ARCHITECTURE.md`, `CHANGELOG.md`, `CONTRIBUTING.md`, `KNOWN_ISSUES.md`, `PROGRESS.md`, `apps/android/build.gradle`, `apps/android/src/main/java/io/prism/pocket/PureReader.kt`, `scripts/android`, `src/main.rs`, `tests/workflows.py`, `ui/canvas.h`, `ui/create/studio.h`, `ui/doc.h`, `ui/flow.h`, `ui/ink.h`, `ui/main.c`, `ui/pages.h`, `ui/pdf_text.h`, `ui/reader.h`, `ui/reading.h`, `ui/shell.h`, `ui/style.h`.

Added paths: `apps/android/src/main/java/io/prism/pocket/ReaderTransform.kt`, `docs/VELOCITY_REPORT.md`, `tests/VelocityGesture.kt`, `tests/velocity`, `tests/velocity_geometry.c`, `ui/flow_math.h`.
