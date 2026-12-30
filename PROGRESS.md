# PRISM — Engineering Progress

## Apex 1 • 2026-12-31 • experimental

Recovered main at 055b68c by importing the clone metadata and reading its index without checking out files. Integrated the extracted Velocity changes in 212733f and ab01510. Office fix 3a3db21 and packaging fix 2c7ed5c. The milestone is identified by v0.1.0-apex.1. Prior checkpoints below are historical.

|Subsystem|Status|Evidence and remaining work|
|---|---|---|
|Office bridge|Verified for the reported PPTX|Reproduced UNO initialization failure. The registry symlink under /usr resolves into /etc/libreoffice/registry. Read-only registry plus private profile restored the actual GTK slide and a valid 113,667-byte PDF. Synthetic concurrent PPTX and Spaces card, Unicode, no-clobber and empty-input tests passed. Complex format fidelity remains unverified.|
|Velocity and reader|Partial|GTK X11/Cairo, six-page PDF, scroll, Down/Up, Ctrl-wheel zoom and F9 round trip inspected. Geometry and admission tests passed. Need cursor drift measurement, real touchpad, gallery, long-file and memory-pressure checks.|
|Fluid|Implemented but unverified in motion|Sidebar interpolation tests passed. Full visual overhaul and Appearance Studio remain open.|
|Foundry and Genesis|Partial|Native Genesis regression passed. Full interactive authoring, recovery, shared assets and delta history pending.|
|Spaces and Files|Partial|Card conversion and 400-document index exercised. Canvas interactions, relink, hierarchy and bundles pending.|
|PDF Studio|Partial|Converter workflow suite passed including rotation, ordering and malformed inputs. Signing and secure redaction not implemented.|
|Independent Office engines|Not implemented for imported documents|Preview requires sandboxed LibreOffice. Native project editors cover a subset.|
|Pocket|Partial|Clean offline release build, matching certificate and update install on Android 15 without clearing data. Cold activity 841 ms. Screenshots verified continuous page 2, Pure, ink and undo, double-tap zoom, PNG and theme switch. No fatal, ANR or OOM in sampled process log. Two-finger pinch and rotation still need validation.|
|Connect|Verified for one-file LAN|Matching codes both directions. A 63,241-byte synthetic PDF returned byte-identically from Pocket over Wi-Fi. Rust loopback and cancellation exercised. Resume, multi-file, discovery and cross-network sync remain open.|
|Packaging|Experimental|Optimized amd64 DEB extracted and compared, user-local binary, desktop entry, shortcut, icons and MIME installed. System replacement blocked by no-new-privileges. Download copies named prism_0.1.0-apex_amd64.deb and PRISM-Pocket-apex.apk. APK local only pending distribution review.|

Next action — instrument continuous-reader anchor displacement on mixed-size pages during repeated zoom, then verify physical pinch, gallery navigation and tab churn. See BENCHMARKS.md. No stable release claim.

## Historical Velocity 2 / Refinement source checkpoint
- Version remains 0.1.0 experimental. This is the complete updated source tree, not a built release, and has no Git history. Original source and Velocity archives are preserved; no remote changes were made.
- New source changes: priority worker admission, viewport render bookkeeping, page group browsing, elastic navigation indicator, lazy Spaces previews, bounded history, Android continuous preview and cancellation-safe page state, Android clean-build CI and packaging provenance. See `docs/REFINEMENT_REPORT.md` for exact coverage.
- Build fix applied: corrected extra closing parenthesis on `src/main.rs:417` (`return Err("...").into());` → `return Err("...".into());`).
- Desktop release & DEB built (`CARGO_BUILD_JOBS=1 CARGO_NET_OFFLINE=true bash scripts/package`, using symlinked `.dev/usr` GTK SDK from previous local workspace):
  - `release/prism` (1.2M) — SHA-256 `f1a6fb3cc31911d3b3feb2f34577711113ef52827946fd6e34b095db5e25a396`
  - `release/prism_0.1.0_amd64.deb` (582K) and `~/Downloads/prism_0.1.0_amd64.deb` — SHA-256 `8d9a90e545105406931bcd5bb72e85e1226567d1bd2006b56789eba6bb54cd29`
  - Installed user-locally from DEB contents (system-wide `sudo dpkg -i` unavailable without interactive auth), preserving existing user data/config: `~/.local/bin/prism`, `~/.local/share/applications/io.prism.Workspace.desktop`, `~/Desktop/PRISM.desktop` (trusted), official SVG (`d929aa89f44f3e14e72ba6ce82bd1b0d31bef3136b4eb1babc81d2cdb5621b64`), raster icons, MIME XML, and docs/licenses. `ldd` clean; `prism --version` → `PRISM 0.1.0`.
- Android release APK built offline (Gradle 8.12, `assembleRelease`, R8 minified, symlinked `.dev/zxing.jar`), `zipalign`ed and v3-signed with existing local evaluation keystore (`local`) to preserve app data:
  - `release/PRISM-Pocket-0.1.0.apk` (2.4M) and `~/Downloads/PRISM-Pocket-0.1.0.apk` — SHA-256 `3cbfa0f151e1c3747a6250d01d80e9e1f040250293f127a5ed63aba7253b5284`
  - Installed via `adb install --no-incremental -r` (`Success`, LAVA LZX419 / Android 15) and launched (`io.prism.pocket/.Pocket`, `Status: ok`, `LaunchState: WARM`, 136 ms).
- Full test suites, benchmarks, and UI regression checks were not run in this pass. Do not publish or push without those gates.

## Architecture Decisions
- Single Rust executable and bounded subprocess jobs, native GTK4 C frontend linked by build.rs (memory constraints), GIO, GtkSourceView, SQLite. No browser runtime. Optional qpdf, Poppler CLI, isolated LibreOffice, GTK media. Liquid Glass uses semantic CSS tokens with soft/solid/native alpha, no claimed blur.
- JSON-C projects under Project: keys, pages and layers, Pango/Cairo preview and export. Separate Space: canvas and per-page ink. Pocket uses Kotlin Compose and Android APIs. PR1 is foreground one-file pinned TLS, no discovery or automatic sharing. See ARCHITECTURE.md, COMPETITIVE_ANALYSIS.md, docs/CONNECT_PROTOCOL.md.

## Completed in previous verified baseline (not reverified in Velocity)
- [x] Desktop Core: GTK tabs, native Files listing, panel controls, theme switching, Markdown save, image/PDF rendering, WebM playback, Spotlight FTS5 content match and shelf placement exercised on Xvfb.
- [x] Desktop Canvas: sticky and file cards, movement and connecting two cards verified. PDF stroke persisted on page return.
- [x] PDF and Conversion Studio: CLI merge, reorder, compression, rotation, thumbnails, images to PDF, CSV/JSON, archive safety and no-clobber checks. Visual thumbnail reorder/export exercised.
- [x] Connect: Rust↔Rust and Rust↔Kotlin/JDK loopback both directions, bad pin, replay and approval gating tested.
- [x] Pocket: optimized local evaluation APK assembled (including `PureReader.kt` local ink markup) and v3 signature verified (`release/PRISM-Pocket-0.1.0.apk`). Earlier branded build verified on Android 15; latest `PureReader.kt` build still needs device testing.
- [x] Desktop packaging & install: fixed `scripts/package` (`umask 022`, `chmod 755 "$stage"`) so DEB root `./` is `0755` instead of `0700`. Built `release/prism_0.1.0_amd64.deb`, installed user-locally from exact DEB contents with launcher (`Name=PRISM`), desktop shortcut using official `prism-premium.svg`, MIME, and icons; launched cleanly on Wayland and smoke-tested `prism convert csv-json`.
- [x] Genesis smoke tests: report heading edited, typed visual mark positioned, PDF text extraction confirmed. Duplicated/reordered two slides and verified PDF order, exported .prism and reopened it. SUM of 14 and 18 exported as 32 in CSV. Last smoke check copied rendered PDF page plus ink to artboard.

## In Progress
- [ ] Genesis native editors, Markdown-style formatting, templates, authoring history, slide presentation, image layers, sheets, and exports are partial. Native image picker and full crash testing remain open. Project JSON persists locally. Visual signatures have no certificate meaning.
- [ ] Liquid Glass appearance, scoped search, browser, Peek and device popover need final regression and accessibility review. Some screenshots predate fixes.

## Remaining
- [ ] Desktop: refine responsive chrome, theme files/backgrounds, context menus, advanced tab/split/session handling, batch file actions, tags, duplicates, search scope/index maintenance, caching, shortcuts, editor/Markdown/JSON/data tools, gallery/image effects, media controls, Office and remaining format coverage.
- [ ] Spaces: hierarchy, blocks and multiple views, spatial indexing, grouping, thumbnails, stylus, layer editing, portable bundles, backup/relink and cross-document shelf flows.
- [ ] Genesis: rich WYSIWYG, full layout/pagination, tables/charts/equations, image transforms, master slides/effects, spreadsheet formulas/import, Office interoperability, templates, versioned schema/migrations, safe history and full export center.
- [ ] PDF: advanced page operations, forms, overlay/annotation interoperability, metadata, protection, OCR/print, verified redaction and certificate signing/validation. No secure redaction or digital signing claims.
- [ ] Connect/Pocket: LAN and physical tests, trust/revocation, resume, multi-file, discovery, optional cross-network/guest mode, routing, clipboard and handoff. Selective synchronization unimplemented. Mobile editing, scanning, PDF and Spaces parity incomplete.
- [ ] Engineering: finish targeted research, security/permissions audits, robust fixtures, Linux and Android UI/benchmark gates, README, contribution/security/community docs, changelog, issues/PR templates, CI, audit/SBOM/license attribution, release checksums, tested deb and optional Flatpak. Keep commits scoped, no artificial count.

## Blockers for this source checkpoint
- Cargo/rustc, GTK4/GtkSourceView SDK, Android SDK/Gradle and ADB device are unavailable here. Verify optional Office and media dependencies on the actual development host. Historical device and installation records below do not establish current support.

## Known Issues
- See KNOWN_ISSUES.md and docs/REFINEMENT_REPORT.md. Current source has no new release build or hardware benchmarks. Preserve ignored files, local signing material and user data.

## Verification
- f105a5e: cargo build --release --offline, tests/workflows.py and tests/connect.py passed. Latest debug cargo build --offline succeeded. No full Genesis release run. See BENCHMARKS.md for valid baseline only.
- UI: docs/screenshots/ plus ignored .dev/field.pdf, slides.pdf, deck.prism, study.csv and .dev/Samples. Xvfb/X11 Cairo only. No physical mobile, Wayland, KDE, HiDPI or installation sign-off.

## Current Working Context
- Branch `main` (personal repo `https://github.com/ashutosh-tanguria/prism-workspace.git`), history preserved with no force-push or rewrite.
- Active: `ui/create/{model,render,sheet,studio,pictures}.h`, `ui/{main.c,doc.h,shell.h,home.h,spotlight.h}`, `assets/material.css`, Rust `src/main.rs`, `src/connect.rs`, `apps/android/src/main/java/io/prism/pocket/{Pocket,PureReader,Direct,Glass}.kt`, `scripts/`, `tests/`.
- Ignored local root file `prism-premium.png` left untouched and uncommitted.
- Commands from repo root: `cargo build --offline`, `bash scripts/package`, `bash .dev/android assembleRelease`, `scripts/sign-test`. `.dev/env` changes HOME, use in subshell only.

## Historical installation status & artifacts (2026-12-30 IST, prior source)
- System-wide `sudo dpkg -i release/prism_0.1.0_amd64.deb` was not run because `sudo` required interactive authentication. All 13 DEB `Depends` packages are already installed; no extra dependencies were installed.
- Installed for current user directly from the built DEB (`dpkg-deb -x`):
  - Binary: `~/.local/bin/prism` (SHA-256 `f7fa437cef64c5caef4706849c955141745b5bde43c14c95d61e43c11e50df52`, on `PATH`, `ldd` clean).
  - Launcher: `~/.local/share/applications/io.prism.Workspace.desktop` (`Name=PRISM`, validated).
  - Desktop shortcut: `~/Desktop/PRISM.desktop` (`Name=PRISM`, validated, trusted via `gio`, `Icon=~/.local/share/icons/hicolor/scalable/apps/io.prism.Workspace.svg`).
  - Official SVG: `~/.local/share/icons/hicolor/scalable/apps/io.prism.Workspace.svg` (SHA-256 `d929aa89f44f3e14e72ba6ce82bd1b0d31bef3136b4eb1babc81d2cdb5621b64`, byte-identical to `assets/prism-premium.svg`).
  - Raster icons, MIME XML, and docs/licenses installed under `~/.local/share/`; icon, desktop, and MIME caches refreshed.
- Runtime check: `~/.local/bin/prism --new-window` launched cleanly on live Wayland (`wayland-0`, `ubuntu:GNOME`) with zero errors; `prism convert csv-json` smoke test returned `[{"a":"1","b":"2"}]`.
- Preserved artifacts in ignored `release/` (all verified with `sha256sum -c release/SHA256SUMS`):
  - `release/prism` (1.1M) — `f7fa437cef64c5caef4706849c955141745b5bde43c14c95d61e43c11e50df52`
  - `release/prism_0.1.0_amd64.deb` (561K) — `ad5ec0bbe672cc3bcf453e9f4f13e7cfb0d48e5b7ba95399892a7d6b2d324660`
  - `release/PRISM-Pocket-0.1.0.apk` (2.3M, local evaluation v3-signed) — `ee35dac2e30219ee089447cf5b22f3c3beb130748a1d316473a48a5e5a1ddce1`
  - `release/PRISM-Pocket-0.1.0.apk.idsig` (26K)
  - `release/cargo-sbom.txt` (2.3K) — `cf4119816047b42a82f19b67feea4de674eaa32f710d1dbe4e1e25ff8d6b09b8`
  - `release/SHA256SUMS`
- Security audit: checked tracked files and full Git history for secrets, signing keys, credentials, IPs, emails, personal files, and forbidden binaries — none tracked. Sanitized device model reference from `docs/VERIFICATION.md`.

## Historical baseline handoff (superseded by Current Status above)
1. Optional system-wide DEB install: `sudo dpkg -i release/prism_0.1.0_amd64.deb` (user-space install already works; do not install unrelated deps without asking).
2. Test latest `release/PRISM-Pocket-0.1.0.apk` (`PureReader.kt` local pen/highlighter/undo/redo ink markup in Pure mode) on a physical Android device via ADB, plus remaining camera/in-flight cancellation checks.
3. Capture/verify remaining desktop UI regressions on Wayland/live GNOME (Connect popover shadow, margin/header/footer controls, Spotlight result navigation, docking/inversion, HiDPI, accessibility).
4. Continue remaining items in `Remaining` above (Genesis parity, Spaces, PDF/redaction/signing, Connect resumable/multi-file/LAN hardening, release CI/signing). Do not publish a stable release yet.

## Ascension checkpoints
- Resumed from clean main at 5d20086. Isolated copy of Orbit artboard exercised on Xvfb. Resize, drag, flip, fade, rotate, raise/lower and autosave exercised. Fixed quarter-turn selection mismatch and clipping. Sheet B4 edited from SUM to =B2*B3, displayed 252 after blur and persisted formula.
- Debug build and bash tests/genesis .dev/asc/reopen-orbit.prism passed. Reparsed stored artboard, exported PDF (one page), PNG (1920×1080), editable JSON and checked equality. Fixture covers quoted CSV, formula value, existing destinations, rejected stale writes, malformed pixels, references and trailing bytes. Saved snapshots recoverable, no recovery for pending failed writes. See schemas/project-v1.md. Large image histories remain costly.
- c8dcd97 Genesis checkpoint. Pure and Focus tested on Xvfb debug with Orbit. Ctrl+Shift+F → Ctrl+Shift+Z → Page Down → Escape twice restored workspace at page 2. F9 alias and F11 independent, F10 reveals controls. Power User offers alternate pair. No fullscreen window manager verification. Next replace inline ink tools.
- e489867 Pure checkpoint. New floating ink palette toggled via Ctrl+Shift+A in Pure. Xvfb pointer highlighter, undo, redo and page return preserved old and new strokes. Additional drawing and shape tools compile, lasso deletes strokes by first point on active layer. Dock movement, touch, stylus and every tool combination still need device and interaction tests. Next PDF text selection and search.
- b8bf0b3 ink checkpoint. Ctrl+F now requests Poppler word boxes (first 500 pages, 100k words, 16 MiB TSV). Verified search, drag selection and contextual title highlight on field.pdf, return to Normal, Orbit page 2 restored across relaunch and F10 keyboard island on Xvfb. Added fit width, single bookmark per source revision, backgrounds and display-only inversion. Full spread/continuous reading, region tools and automatic word loading pending. Next CSV and PDF composition.
- 4a136b9 reader checkpoint. Debug converter and native Genesis suites passed including CSV → .prism limits, MIN/MAX/COUNT/AVERAGE, PDF insertion and replacement with a second file. New document margin/header/footer controls and centering compile, visual verification pending. Next Canvas stroke culling and Spotlight scopes.
- aa9e86c Studio checkpoint. Canvas records bounds on new vector strokes, skips offscreen strokes and subpixel samples. Added Notes, Canvas objects and Annotations (text comments) scopes, indexed match routing and stale-file cleanup. Debug tests/index.py passed with 400 synthetic documents, deletion and change refresh. UI result navigation pending. Next polish desktop and receive controls.
- 621b9b9 search checkpoint. Xvfb review exposed a strict json-c 0.18 literal UTF-8 rejection after escapes in the saved Field research report. Regression test with bullet, Hindi and supplementary characters and the actual report round trip passed after escaping non-ASCII for strict parsing.
- 914da41 Unicode fix, 540ae62 compact Glass, 50daa6c explicit receive path and stop control. Pocket offline assembleRelease passed with image/PDF Pure, pinch zoom, fit and transient navigation. No ADB device. Existing authenticated single-file protocol retained. Selective sync remains deferred pending reliable resumable transfers. Next package and validate.
- 89e0618 Pocket evaluation APK assembled and v3 signature verified locally. Release package generated with 62 Cargo license files and custom project MIME. Extracted DEB identical binary launched 18 times on isolated Xvfb. Converter, Genesis, index, Rust loopback and cached Kotlin peer checks passed. BENCHMARKS.md records measurements. Not installed. Fresh light/dark, Pure, palette, report, slides, artboard, canvas, search and Connect images inspected from .dev/asc. Connect popover showed black shadow area under Xvfb. Next contributor docs and remaining release gates.
- c3555d6 packaging, 920173b contributor docs. Six-page mixed-size PDF exercised in continuous and two-page layouts, pointer scrolling on Xvfb. Layout uses up to six cached page slots, preserves per-page aspect and opens single-page mode for editing and search. Extra spacing with mixed sizes. File imports now use O_NOFOLLOW, descriptor checks and bounded reads. Authorized LAVA LZX419 detected on Android 15. Next verify branded installation and transfers.
- 0522764 reader layouts. Official assets/prism-premium.svg preserved byte-for-byte (SHA-256 d929aa89f44f3e14e72ba6ce82bd1b0d31bef3136b4eb1babc81d2cdb5621b64). Shared title, Home, settings and About art. Android API 35 LAVA LZX419 accepted signed update install, cold start 1935 ms. Inspected official logo, PDF and image Pure controls, PDF page advance and rotation, image, text editor, WebM preview and share chooser. First LAN pairing matched but Android hard-link publication failed. Retesting with non-replacing private-directory move. User PNG at root untouched.
- cf42be3 branding. Physical Android checks on first branded APK — documents picker selected the six-page QA PDF, page 2 retained across portrait/landscape, system share chooser launched without sending, Spaces stroke undo/redo, native image picker → one-page PDF saved and pulled, qpdf --check passed. Warm activity opens for PNG/WebM/text were 124/106/102 ms, before content readiness. Light status bar contrast and receive publication fixes in progress.
- Physical hotfix APK installed with adb install --no-incremental -r. No uninstall or data clear. Signed APK 2,358,207 bytes. New light Home and dark Connect inspected. LAVA LZX419 on actual Wi-Fi exchanged 38,433-byte generated PDF against Rust host in both directions. Matching codes before each approval, byte-identical round trip. Cancelling on phone exposed desktop approval wait ignoring disconnect. Next fix poll and retest.
- 2afa940 phone fixes. Desktop poll now observes peer close during approval. Physical cancellation retest and local disconnect regression passed. First camera scan reached authenticated desktop approval. ADB dropped before code comparison, host terminated without publishing. Branded optimized DEB unpacked and matched binary, exact SVG and eight raster sizes, MIME and launcher checked. Converter, report, Orbit, index and Rust loopback passed. Next capture final evidence.
