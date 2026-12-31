# PRISM — Engineering Progress

## Daily-driver continuation from 36eb287

New work is limited to PDF and presentation reading, Pocket, continuity, Spaces and search. PS3 pairs a desktop library with Pocket, resumes transfers, rechecks content, schedules reconnects, and exchanges reading position and normalized ink. See docs/CONNECT_PROTOCOL.md. Pocket also draws ink in continuous mode and renders grouped slides, connectors, equations in linear notation and simple tables. Desktop adds an ink-flattening PDF export, adaptive text windows, corrected presentation zoom, collection navigation and recursive Spotlight. Qualification is recorded separately in DAILY_DRIVER.md. Earlier stop and next-step notes below are historical.

### Qualification and delivery

Daily-driver score under the 59-item checklist is 57 implemented and 28 verified, including retained baseline checks. Two partial items do not earn implementation credit. This is not the Zenith roadmap score. Details, limitations and evidence are in DAILY_DRIVER.md.

Latest local work adds conflict-preserving, hash-verified write-back and new-file creation to the selected Android document provider during paired wireless sync, with a temporary provider backup for failed writes. Paired readings also send desktop shapes, arrows, comments and sticky notes as read-only objects that Pocket renders. Pocket adds a bounded text-only legacy .ppt reader. Native desktop and Pocket slides now draw common autoshapes, connectors and arrowheads. Invitations prefer overlay addresses and accept comma-separated relay candidates. Android Kotlin compiles with the recovered SDK; a signed APK was installed and cold-launched in 1024 ms, but the phone became unauthorized before functional device checks.

- bc63dfd added PS3, 23457ab added reader, slides and workspace changes, 3de74ae corrected GTK compilation and the partial-record assertion. fc71088 fixed Android scheduling permission, contrast and three-way stroke reconciliation. 60a098b added opt-in background serving. The systemd unit was generated in an isolated config and checked. The paired-only process answered a discovery probe, served the manifest and stopped after revocation. No user service was enabled.
- The local TLS test covered a dropped upload, resumed download, wrong client, traversal rejection, duplicate ink suppression, replacement and erasure. Physical Pocket restored a three-page PDF at page 2 via the fallback over an ADB reverse forward and returned a new stroke to the isolated desktop SQLite profile. This does not establish LAN or cross-network reachability. The phone did not associate with a saved network. Wi-Fi restored to off, test pairing removed, temporary port removed. Android JobScheduler listed the persisted periodic job before removal.
- Consolidated checks passed PR1/PR2, recursive FTS refresh, marked PDF page isolation, source preservation, selective crop, page 520 search, academic table edit/reopen and two-page PDF output via both engines. Inspected GTK search, slideshow, board, hierarchy, group focus and linked-card opening. Xvfb reported DRI3 unavailable. The wrapper treated “error” in this warning as a failure. No GTK diagnostic followed. Phone PDF and PPTX swipe, ink and undo/redo ran before the contrast and scheduler correction. The final replacement passed the signed update, PDF handoff, ink and corrected-title check.
- Final user-local launchers and binaries match the package installation paths. Downloads hashes are e4756413157721abc7343178a080fd1861c72f3c70c6ecb3a6ceb029a1b71302 for prism_0.1.0-daily-driver_amd64.deb and 8f2c32ebe830248040034ee3c32a06a292c84429ccb00ee9d3f8229ec13f3903 for PRISM-Pocket-daily-driver.apk. No root package replacement or clearing data.
- Next qualification requires a joined LAN, a provisioned forward or overlay for separate networks, physical gesture input, broader legacy deck fixtures and longer offline recovery. Provider sync currently imports read-only originals to the managed library. Desktop-only rich ink remains local. See docs/CONNECT_PROTOCOL.md.

## Daily-driver delivery · 2026-12-31 · stopped

Resumed the four local commits through dd38ede and preserved the unfinished crop, bookmarks and presentation changes. Implemented bounded text windows, keyboard navigation, selective crop and fullscreen in b0131e3. Added PR2, portable reading handoffs, Pocket improvements and selective Android file sync in bd1bcb7. Refined Spaces, reader focus, Office preview export and visual materials in dc8c819. No unrelated work resumed. The detailed daily checklist and outstanding limitations are in [DAILY_DRIVER.md](DAILY_DRIVER.md).

The optimized Ubuntu executable matches the extracted DEB and active user-local installation. Desktop and app launchers updated. The system-owned copy remains older. Pocket was signed with the existing certificate, installed in place and compared with the pulled APK. Local files in Downloads are prism_0.1.0-daily-driver_amd64.deb (SHA-256 de86305f5caf3d0a1beaea8a72907675b76033f185fe2bc3c07bff83a3394763) and PRISM-Pocket-daily-driver.apk (SHA-256 c123cc1a5356e14785f689b382491e1432614cf6931491d9910543902cd99bc2).

Targeted checks covered the 520-page search fixture, qpdf edits, academic slide edit/reopen, native and sandboxed Office preview, phone PDF and PPTX swipe and ink, verified resume, conflict-preserving folder sync, and a physical PDF handoff in both directions over an ADB tunnel. Local evidence is under .dev/daily. Cross-network relay, full diagram fidelity, hardware pinch smoothness, unattended synchronization and remaining visual qualification are open. These are evaluation builds. Do not automatically resume any deferred roadmap.

## Daily driver · 2026-12-31

Current priorities supersede the old sequence. P0 PDF and academic presentations, desktop polish, Android and trusted continuity. P1 Spaces, files and search. P2 advanced authoring and spreadsheet compatibility retained. Keep sandboxed Office fallback until native fidelity gates pass.
7897d9e Pocket recovery installed with certificate and APK match. bcb7034 native slide timing and interruption verified in GTK. Connect now injects approved channels through src/transport.rs. Cargo tests checked truncated and corrupt streams, duplicate preservation and receipt. Optimized local 32 MiB transfers passed in both directions including pin mismatch, replay and approval disconnect checks. PR1 remains single-file LAN only. Pushed through 4612c46. Native text indexing with PATH disabled extracted 57,040 words across 620 generated pages. GTK drag, Ctrl+C, paste, persisted highlighting and multi-space phrase search to page 620 passed. Six distinct wheel frames observed in Xvfb, which does not qualify real touchpad latency. Index bounded at 100,000 words or 16 MiB. Next add bookmark collections and fullscreen presentation controls.

## Active · 2026-12-31 · resumed from 118a263

STOP revoked. Origin main already contained 118a263. Continuous annotation history now uses bounded page and file-version keys, rolls back cancelled gestures and clears stale surfaces during single-page loading. Ubuntu GTK on Xvfb reopened the prior two strokes, edited both columns, undid page 1 independently after page 2, cancelled a drag, zoomed and scrolled to page 3, then drew and undid/redid in single-page mode. SQLite counts checked after edits. tests/ink_history.c passed. Weighted implementation 3.57%, verification 3.22%. Reader commit 8df325e. ADB reconnected. Board view, slide motion and sheet range C checks passed. Native shared XLSX formula expansion passed tests/typed_sheets.py with openpyxl and PATH disabled for PRISM. Origin main confirmed push through 5acd61a. Calendar styles now preserve 1900 and 1904 serials and format selected cells. Both calendars passed independent two-sheet reopen, mixed epochs rejected. C checks covered leap boundaries and format switching. Next integrate motion and recovery builds. No public release.

## Historical STOP · 2026-12-31 · Zenith Infinity handoff

**Stopped by explicit request.** Resume only on renewed instruction. Main started at 77ef1eb. Latest implementation checkpoint is c85aa87. The following documentation-only commit contains this handoff and can be identified with `git log -1 -- PROGRESS.md`. No push during this session. Local tracking ref origin/main remained at 77ef1eb. Preserve all Apex, Omni, Zenith and Infinity requirements, the local signing identity and installed data. No stable release or public APK.

**Acceptance** — 3.28% weighted implementation and 2.93% weighted verification. See COMPLETION.md for all 366 statuses and percentages for each of 18 subsystems. Shared asset storage passed compression, deduplication, snapshot retention, rollback, corruption rejection and collection checks. All other newly touched workflows retain partial status. Office independence is partial and production readiness remains blocked.

**Exact next action after authorization** — inspect `.dev/infinity/ink/{palette,ink,done}.png` and the synthetic workspace under `.dev/infinity/ink/data`. Confirm that strokes at the two test positions were stored on distinct PDF pages, then reopen the same synthetic PDF in that isolated profile and verify page-local undo/redo, scrolling, zoom, two-column placement and switching back to single-page editing. Review `ui/flow_ink.h`, `ui/flow.h`, `ui/ink.h` and `ui/palette.h` for stale references on page eviction, replacement and cancelled drags. The debug build ran and produced captures before STOP. The outcome of this interaction was not inspected. No claim of verified continuous editing.

### Integrated work and evidence

- 113a755 and bd18084 — ui/create/history.h, assets.h and recovery.h. Reversible project changes bounded to 128 edits and 32 MiB, compressed SQLite picture references and transactionally maintained recovery. Focused project_history.c and project_assets.c passed. Portable v1 copies still embed pixels. Crash injection and long-session pressure remain open.
- 3d9690a, 88da866, 18a36f5, 3f63e42 — src/office/{word,inline,table}.rs and ui/create/{inline,tables,outline,caret}.h. Mixed paragraphs and PNG/JPEG anchors, image transforms, section headers/footers, nearest margin presets, simple rectangular tables, heading navigation and direct paragraph editing. python-docx reopen, external-link rejection and Cairo placement passed. Inspected GTK click/type, selection and outline. Source markers remain editable and Home can place text before a heading marker. Tables still use pipe-separated source. Complex tables, floating drawings, true page fidelity and general rich text remain unresolved.
- c905692, ea6fdfc, 22cf3e8, 3866a5c — src/office/grid.rs and ui/create/{sheet,formula,ranges,coordinates}.h. Typed sparse XLSX and CSV, viewport, keyboard and range operations, bounded local formula evaluation. Genesis, openpyxl and GTK AA5000 edit passed. Maximum 200,000 populated cells per sheet subject to project limits. Cross-sheet dependencies, shared formulas, full formatting, charts and large-workbook performance remain open. See schemas/project-v1.md.
- 3d9690a and 5c4e495 — src/office/slides.rs and ui/create/slides.h. Four layouts, editable text and basic geometry, speaker notes and images. Native rendering and python-pptx reopen passed. Master layouts, complex transforms and typography remain incomplete.
- 0641c8a and 290b534 — ui/card_links.h, canvas.h, file_actions.h and quick_look.h. Distinct PDF and slide thumbnail tests, stale relink rejection, GTK adjacent text preview and byte-identical multi-file copy passed. Check real relink UI and thumbnail clipping. Optional sandboxed Office still backs slide thumbnails. File copies require regular files and hard-link support, moves are same-volume, Trash restore is absent. A transient label measurement warning was observed.
- 210e874 — Pocket Notebook.kt and NoteHistory.kt. Kotlin NotebookChecks passed grouped history, redo invalidation and bounded import. Optimized R8 APK signed with existing local key, certificates compared before adb install -r, installed APK pulled and matched byte for byte. Cold launch 1313 ms. Import, Undo, Redo and Previous version controls present. No user notes edited for verification. Test actual restore and physical pinch separately.

### Unfinished integration and release gates

- c85aa87 preserves in-flight work exactly at interruption. Beyond continuous ink, review ui/board_view.h and canvas.h for minimap, fit and resize, ui/create/slide_motion.h for transition lifecycle, and ui/create/{sheet_ops,sheet_styles}.h plus src/office/sheet_styles.rs for sort/filter and XLSX styles. Final combined tree was not built or qualified. After the ink check run the existing tests/board_view.c, slide_motion.c and sheet_ranges.c individually via PRISM_TEST_SOURCE and bash tests/genesis, then tests/typed_sheets.py. Verify actual GTK behavior and motion recordings before upgrading statuses.
- Optimized Ubuntu DEB at `release/prism_0.1.0_amd64.deb` corresponds to 3f63e42, before the final in-flight checkpoint. Packaging and its SHA256SUMS passed. Optimized Office, converter, 809-file index, sandboxed preview and 32 MiB Connect tests passed. The first Connect attempt hit a /tmp quota. Use `TMPDIR="$PWD/.dev/infinity/tmp"` for large temporary fixtures. The existing Python environment is /tmp/zenqa/bin/python. Desktop installation, shortcut refresh, Downloads DEB and paired checksum publication were not performed for this build. Earlier Zenith desktop remains installed. Android local artifact is `~/Downloads/PRISM-Pocket-infinity.apk`.
- Before a new milestone reconcile README and architecture text that still describes the older 8×20 grid, slide and document limits. Recheck clean integrated builds, release checksums, installed identity and CI after push. No remote CI evidence for this session. System elevation restrictions and Android redistribution review remain open.
- Continue the unchanged ledger after integration. Major gaps include secure PDF redaction and signing, advanced authoring and creative tools, workspace bundles and hierarchy, app-wide appearance and motion, mobile workflows, authenticated multi-file resume and cross-network relay, selective sync and conflict handling, security and sustained performance. Ubuntu and connected Android only. Other OS support is unverified.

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
