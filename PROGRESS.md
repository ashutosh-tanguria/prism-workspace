# PRISM — Engineering Progress

## Current Status
- Current phase: Genesis B–F integrated in development. Owner requested immediate stop for handoff.
- Current version: 0.1.0 experimental, Ubuntu 26.04 amd64. Last updated 2026-12-30 IST.
- Last verified commit: f105a5e release tests before Genesis. 81b4b3b latest code checkpoint built in debug and visually smoke-tested only.
- Overall readiness: partial. No final desktop installer or current release build. Android evaluation APK only.

## Architecture Decisions
- Single Rust executable and bounded subprocess jobs, native GTK4 C frontend linked by build.rs (memory constraints), GIO, GtkSourceView, SQLite. No browser runtime. Optional qpdf, Poppler CLI, isolated LibreOffice, GTK media. Liquid Glass uses semantic CSS tokens with soft/solid/native alpha, no claimed blur.
- JSON-C projects under Project: keys, pages and layers, Pango/Cairo preview and export. Separate Space: canvas and per-page ink. Pocket uses Kotlin Compose and Android APIs. PR1 is foreground one-file pinned TLS, no discovery or automatic sharing. See ARCHITECTURE.md, COMPETITIVE_ANALYSIS.md, docs/CONNECT_PROTOCOL.md.

## Completed
- [x] Desktop Core: GTK tabs, native Files listing, panel controls, theme switching, Markdown save, image/PDF rendering, WebM playback, Spotlight FTS5 content match and shelf placement exercised on Xvfb.
- [x] Desktop Canvas: sticky and file cards, movement and connecting two cards verified. PDF stroke persisted on page return.
- [x] PDF and Conversion Studio: CLI merge, reorder, compression, rotation, thumbnails, images to PDF, CSV/JSON, archive safety and no-clobber checks. Visual thumbnail reorder/export exercised.
- [x] Connect: Rust↔Rust and Rust↔Kotlin/JDK loopback both directions, bad pin, replay and approval gating tested.
- [x] Pocket: optimized local evaluation APK assembled and signature verified. No Android runtime verification.
- [x] Genesis smoke tests: report heading edited, typed visual mark positioned, PDF text extraction confirmed. Duplicated/reordered two slides and verified PDF order, exported .prism and reopened it. SUM of 14 and 18 exported as 32 in CSV. Last smoke check copied rendered PDF page plus ink to artboard.

## In Progress
- [ ] Genesis native editors, Markdown-style formatting, templates, authoring history, slide presentation, image layers, sheets, and exports are partial. Latest focus/display fix, layer transforms, picker, malformed imports, autosave and round trips need verification. Project JSON persists locally. Visual signatures have no certificate meaning.
- [ ] Liquid Glass appearance, scoped search, browser, Peek and device popover need final regression and accessibility review. Some screenshots predate fixes.

## Remaining
- [ ] Desktop: refine responsive chrome, theme files/backgrounds, context menus, advanced tab/split/session handling, batch file actions, tags, duplicates, search scope/index maintenance, caching, shortcuts, editor/Markdown/JSON/data tools, gallery/image effects, media controls, Office and remaining format coverage.
- [ ] Spaces: hierarchy, blocks and multiple views, spatial indexing, grouping, thumbnails, stylus, layer editing, portable bundles, backup/relink and cross-document shelf flows.
- [ ] Genesis: rich WYSIWYG, full layout/pagination, tables/charts/equations, image transforms, master slides/effects, spreadsheet formulas/import, Office interoperability, templates, versioned schema/migrations, safe history and full export center.
- [ ] PDF: advanced page operations, forms, overlay/annotation interoperability, metadata, protection, OCR/print, verified redaction and certificate signing/validation. No secure redaction or digital signing claims.
- [ ] Connect/Pocket: LAN and physical tests, trust/revocation, resume, multi-file, discovery, optional cross-network/guest mode, routing, clipboard and handoff. Selective synchronization unimplemented. Mobile editing, scanning, PDF and Spaces parity incomplete.
- [ ] Engineering: finish targeted research, security/permissions audits, robust fixtures, Linux and Android UI/benchmark gates, README, contribution/security/community docs, changelog, issues/PR templates, CI, audit/SBOM/license attribution, release checksums, tested deb and optional Flatpak. Keep commits scoped, no artificial count.

## Blockers
- LibreOffice and ffmpeg absent. No ADB device/emulator. No system package installation authorized. Local .dev SDK headers, Xvfb and Android cache used. Git signing unset, local commits unsigned.

## Known Issues
- See KNOWN_ISSUES.md. Prior session release binary predates Genesis. scripts/package references incomplete notices. No independent security review. Preserve ignored files, local signing material and user data.

## Verification
- f105a5e: cargo build --release --offline, tests/workflows.py and tests/connect.py passed. Latest debug cargo build --offline succeeded. No full Genesis release run. See BENCHMARKS.md for valid baseline only.
- UI: docs/screenshots/ plus ignored .dev/field.pdf, slides.pdf, deck.prism, study.csv and .dev/Samples. Xvfb/X11 Cairo only. No physical mobile, Wayland, KDE, HiDPI or installation sign-off.

## Current Working Context
- Branch main. Latest implementation 81b4b3b, clean after checkpoint. Following docs-only handoff commit is HEAD. No remote push.
- Active: ui/create/{model,render,sheet,studio,pictures}.h, ui/{main.c,doc.h,shell.h,home.h,spotlight.h}, assets/material.css. Rust src/main.rs, src/connect.rs. apps/android, scripts/, tests/.
- Commands from repo root: cargo build --offline, bash .dev/rebuild .dev/deck.prism .dev/Samples/Orbit.pdf (isolated display helper), bash .dev/shot PATH. .dev/env changes HOME, use in subshell only. .dev/android wraps cached Gradle and SDK. Local test helpers are ignored.

## Next Actions
1. Start with git status and this file. Resume at the raster artboard made from Orbit.pdf. Test drag/resize, flip/fade, export and reopen, then sheet formula focus and CSV, project recovery and malformed inputs. Fix observed defects before expanding.
2. Review authoring limits, shared model validation, image memory, no-overwrite and autosave conflicts. Document schemas. Format new files with .dev/usr/bin/clang-format-21 and cargo fmt.
3. Complete integration, contributor docs and packaging. Repeat release workflows and compare corrected benchmarks before publishing any readiness assessment.

## Session Handoff
- Do not restart, repeat the initial inventory or trust old screenshots as final. Keep local-only, explicitly consented transfers, no silent installs, no push or publication. Stop requested, no further implementation this session.
