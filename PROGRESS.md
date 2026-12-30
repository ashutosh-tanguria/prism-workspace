# PRISM — Engineering Progress

## Apex 1 baseline • 2026-12-31 • experimental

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

## Apex 2 development • main from 39679b1

- Continuous PDF now uses a persistent resource-limited Poppler child per active reader, serialized visible-first requests, direct Cairo pixels, 45 s idle retirement and legacy conversion fallback. Single-page editing and initial preview retain the compatibility path.
- Xvfb mixed PDF, debug build. First three requests 38/10/11 ms including IPC, reader/child RSS 162/40 MiB. Three Ctrl-wheel steps each way returned the test pattern to the same pixel row (minimum image difference at zero displacement). Added right rail, double-click zoom and fixed gutter drift. Physical touchpad unverified.
- Next action — Pocket continuous pinch and animated navigation, signed update and installed-build checks. Historical checkpoints remain in Git.

- Native Poppler GLib geometry, initial raster and thumbnail conversion now precede the CLI fallback. Optimized converter workflow passed including mixed sizes, rotation and malformed files. Added floating bottom controls, Pure annotation entry and debounced fractional position for single-column flow. Installed checks pending.

- Pocket continuous pages now support centroid zoom, double tap and bounded panning. Compose navigation uses independent spring edges. Offline release build and matching certificate verified. Updated BDNPHU25IB047518 in place, pulled APK identical to ~/Downloads/PRISM-Pocket-omni.apk, cold activity 1153 ms. Double-tap visibly enlarged the continuous test page. Real two-finger contact remains unverified.

## Omni • 2026-12-31

- Portable Rust library for CSV/JSON, sheet import and PR1 validation passes the locked no-default-features check. Linux adapter owns restricted Office discovery, process limits, approval poll, protected source opens and no-clobber publication. DEB packaging accepts a compiled binary. PORTABILITY.md and docs/CONNECT_PROTOCOL.md describe actual boundaries.
- Ubuntu optimized build, concurrent PPTX and Spaces conversion, converter suite and 32 MiB loopback both directions passed. Extracted user-local binary matched the release executable. Xvfb reader restored the scrolled viewport after closing and reopening. Phone recording exposed a second rectangular touch indication behind the moving pill and page counter lag. Next verify the fixes on the signed update.

### Installed verification • 2026-12-31

- Main after 817eab6. Both shells now show one moving indicator. Removed Compose touch indication from tabs, retained tab selection semantics and keyboard focus on GTK. Inspected Android recordings through rapid reversals and GTK frame samples. Rebuilt and updated in place, certificate matched, installed APK byte-identical, 1179 ms activity startup. Double tap and scrolling passed on the synthetic PDF. Counter now reads 3 when page 3 dominates and the footer of page 2 is visible.
- Desktop page tracking uses visible area independently of the saved top row. Confirmed zero pixel vertical displacement after reopen. Seeded the initial cached surface from the existing texture to remove duplicate raster work. Final installed Xvfb session requested adjacent pages 3 and 5 around restored page 4. Verified Pure, toolbar, zoom and scrolling. Sampled redraw times include a 60 ms initial frame under build load. No continuous 60 fps guarantee.
- Local outputs in ~/Downloads are prism_0.1.0-omni_amd64.deb and PRISM-Pocket-omni.apk with PRISM-omni.sha256. User-local executable, launcher and shortcut refreshed. Public APK redistribution and stable release remain gated.
- Next action — test simultaneous two-finger contact on Pocket and a real laptop touchpad, then profile the initial decode and memory under long-document tab churn. Remaining Apex areas retain the partial or unimplemented status above. No non-Ubuntu desktop tested.

## Zenith · native interchange

Portable ZIP/XML import and fresh Office export now feed Create. Independent Python producers/readers passed all three synthetic round trips with PATH disabled, including Unicode, reordered slides, imported notes, local formulas, malformed package rejection and no overwrite. See README for material losses. Native compatibility remains partial. Full-fidelity preview still uses the sandbox.

### Zenith · Sheets and storage

Genesis checks passed chained arithmetic, precedence, dependent recalculation, range aggregation, cycle and divide errors. SQLite now preserves one previous committed Create revision transactionally. Tests covered rollback, stale writes and deletion. The recovery control opens a separate copy. No protection for uncommitted edits during debounce or database corruption. Formula evaluation still walks dependencies on demand within A1:H20.

### Zenith · installed desktop and Pocket

- Ubuntu user-local DEB extraction matched the optimized binary. Refreshed launcher and shortcut. DOCX Edit copy, rendered body, typed changes and previous-version recovery passed with isolated XDG state. Fixed temporary import names. Installed XLSX demonstrated 4 → 8 → 15 and 10 → 20 → 33 after editing A1. Formula inspection and sheet title are visible in the grid. Both focused suites passed.
- Android offline release signed with existing local key, compared certificate before adb install -r, pulled identical installed APK. Activity start 1092 ms. Spaces showed the existing notebook. Archive and restore passed. Search, multi-note persistence and SAF export still need device tests. No physical multitouch test.
- Local Downloads contain prism_0.1.0-zenith_amd64.deb, PRISM-Pocket-zenith.apk and PRISM-zenith.sha256. No system elevation, public APK or stable release.

### Zenith · richer native exchange

Extended DOCX to two heading levels, one of bold, italic, underline or strikethrough per run, and explicit page breaks. PPTX speaker notes now export with the slides. Optimized installed worker passed the multi-page DOCX and revised notes fixture without LibreOffice. Independent readers reopened all three formats. The native path still lacks images, tables, complex styling, full slide layouts, typed spreadsheet values and general formula compatibility. Added focused Office CI coverage. Remote CI unverified.

### Zenith · incremental Spotlight

Replaced repeated FTS path scans with one folder-scoped pass and rowid deletion. Unchanged records no longer consume the 400-change batch. Pinned regular file descriptors across plain text, PDF and ZIP readers. Limited Office XML scanning to 16 MiB. tests/index.py passed 400 → 399 → 799 → 809 → 808 documents, including symlink replacement. Separate synthetic DOCX and PDF both matched Quarterly. Debug FTS first query 1.277 ms, warm median 0.521 ms, excluding UI. Refresh remains opt-in, nonrecursive and mtime based. Repeated unreadable inputs can still consume batch slots.

### Zenith · editable slide pictures

- Installed optimized worker and GTK editor verified with an embedded JPEG. Drag changed its saved x coordinate from 144 to 204.76 points and the imported notes appeared in the editor. See docs/screenshots/zenith-slides.png. The bars in the example are a picture, not editable chart data.
- Native fixture verified premultiplied alpha, rotated PNG dimensions, changed position, deduplicated media and independent PPTX reopening. Portable library tests and collected Linux dependency notices passed. Rebuilt DEB, refreshed local executable, launcher and checksum pair. Both GitHub workflows passed through 3bd942a.
- Acceptance coverage is conservative. See COMPLETION.md and scripts/coverage.py. The native path covers a limited subset of three formats. Exact preview remains optional and sandboxed. Public Android distribution needs transitive licensing and source review. Physical pinch, desktop touchpad, broader fidelity, production security and sustained performance remain open.
- Next implementation action is to retain ordered DOCX inline picture anchors and drawing relationships in the portable page model, then verify a mixed paragraph/image export with independent readers. Continue with typed cells, slide layouts, command history and shared assets before broader release qualification.
