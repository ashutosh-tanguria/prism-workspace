# Contributing to PRISM

Use a separate branch and small Conventional Commits. Include a reproducible example, checks run, and screenshots for visible changes. Use generated fixtures without personal data. Read SECURITY.md and CODE_OF_CONDUCT.md first.

## Native build

Use modern stable Rust with edition 2024, Bash, GCC, xxd, pkg-config and the development libraries below. Package names are for Ubuntu. Install dependencies only on a machine you manage.

```sh
sudo apt install build-essential pkg-config xxd libgtk-4-dev libgtksourceview-5-dev libarchive-dev libjson-c-dev libsqlite3-dev libssl-dev qpdf poppler-utils python3-pil python3-gi gir1.2-rsvg-2.0 desktop-file-utils
cargo build --locked
cargo run --locked -- path/to/file.pdf
cargo fmt --check
bash tests/genesis
python3 tests/workflows.py target/debug/prism
python3 tests/index.py target/debug/prism
python3 tests/connect.py target/debug/prism
bash scripts/package
```

A normal checkout uses pkg-config. The ignored .dev/usr tree is an optional local header override. Package generation targets Ubuntu amd64 and needs Python 3, desktop-file-utils, dpkg-deb and the locked Cargo packages cached. Tests use temporary directories. Connect tests open loopback sockets. The optional native paint test runs with PRISM_TEST_SOURCE=tests/paint.c bash tests/genesis on a display. For desktop QA set temporary XDG_DATA_HOME and XDG_CONFIG_HOME before launch. Use an isolated display for tests/bench.py with xdotool and the three local sample files named by that script.

## Brand assets

The sole source is [prism-premium.svg](assets/prism-premium.svg). Run scripts/icons using Python 3, PyGObject, librsvg introspection and Pillow before packaging. Commit the generated Android PNG resources with any official source revision. The DEB includes the scalable SVG and eight raster sizes. The native title bar, About dialog and Home use the embedded SVG.

## Extension points

- **Viewer** — detect and route in ui/doc.h. Use tab() for lifetime tracking, attach a serial-checked worker for expensive decoding and handle missing engines. Verify close during loading and Pure restoration.
- **Engine** — add a Rust operation in src/main.rs, expose its supported inputs and destination extension in ui/studio.h, and cover malformed input and existing outputs in tests/workflows.py. Use argument arrays and staged publication.
- **Theme** — append corresponding name and palette in ui/style.h, preserve persisted IDs and update adaptive and range handling. Use semantic CSS in assets/material.css. Check light, dark, solid, keyboard focus and narrow widths. Android tokens live in Glass.kt.
- **Search** — extend ui/index.h extraction and its allowlist with time, byte and expansion bounds. Keep indexing explicit. Update ui/spotlight.h and tests/index.py for matches and removal.
- **Template** — pair names and starter text in ui/create/model.h. Validate limits with tests/genesis.c and compare preview against exported PDF. Keep schema changes backward compatible.
- **Translation** — no catalog yet. Separate displayed labels from command IDs and tooltip comparisons before translating a control. Add gettext extraction and locale tests for desktop or Android string resources for Pocket. Keep serialized keys stable.
- **Platform integration** — register desktop MIME types in packaging/, matching detection and test fixtures. Use content grants and explicit Android intents. Keep wire changes versioned and check both peers.
- **Tests** — use synthetic fixtures and one regression per behavior. Format C with clang-format and Rust with cargo fmt. Put benchmark data and host details in BENCHMARKS.md.

## Pocket

Use JDK 17, Android SDK 35, build tools 35.0.0, Gradle 8.12 and ANDROID_HOME. Run bash scripts/android for a debug APK. It fetches and checks the ZXing JAR when absent. For an optimized local evaluation, run (cd apps/android && gradle assembleRelease) then bash scripts/sign-test. This last script uses or creates a private evaluation key in .dev/signing. Keep those files local. Never use that identity for distribution. Run scripts/package again to include the evaluation APK in local checksums. Build success does not validate device behavior.

### Velocity math regression
Run `bash tests/velocity` for independent C reader geometry tests and, when kotlinc and a JDK are available, standalone Kotlin transform tests. These do not replace the existing native integration and physical-device checks. The Android Gradle project defaults to the pinned Maven Central ZXing coordinate `com.google.zxing:core:3.5.3`; `scripts/android` can explicitly pass its checksummed local JAR through `-PprismZxingJar`. Never commit local SDKs or signing material.

## Refinement checkpoint
Run `bash tests/refinement` for the standalone motion, scheduler, geometry and Kotlin gesture checks. These are not substitutes for `cargo build --locked` and the native regression suites. Android clean-source CI uses the pinned Maven ZXing dependency and Gradle 8.12.1. Review `docs/REFINEMENT_REPORT.md` before integrating the source archive. The project remains GPL-3.0-or-later.

For the optional Office integration check, install python-pptx in your test environment plus LibreOffice Impress, Bubblewrap, coreutils and Poppler. Run `python3 tests/office.py target/debug/prism`. The test creates a temporary two-slide deck. Never attach personal documents to a regression report.
