# Zenith acceptance ledger

## Initial release decision · 0.1.1

The [release matrix](README.md#compatibility) defines the Ubuntu scope. Core PDF and local file workflows are included. Office editing, optical recognition, network sync and advanced document operations remain experimental. Form filling is disabled. Public Pocket binaries are excluded pending redistribution review.

The ledger below tracks the longer roadmap separately. Full Office and PDF parity, advanced creative tools, desktop ports, extensive appearance work, WAN traversal, rare formats and experimental tools are deferred. Earlier stop snapshots are historical.

---

### Stop snapshot · 1 January 2027 · source `ce553dc`

Phase I implemented 27/280 (9.64%), verified 8/280 (2.86%). Phase II proxy implemented and verified 1/63 (1.59%). Weighted roadmap implementation 9.87%, verification 3.51%. The subsystem table below remains current. Partial rows receive no completion credit. Pocket ODF content interchange and asynchronous file properties remain partial. AcroForm backend changes are unfinished and have only a Rust compile check.

Remaining functional work includes Office fidelity and authoring, PDF forms and security, creative editing, canvas recovery, bulk file operations, mobile scanning and providers, real WAN and background sync, shared persistence and recovery. Appearance, accessibility, interruptible motion, reader gestures and performance measurements remain open. Phase III has not started for this checkpoint.

### Development metrics · 1 January 2027

Run `python3 scripts/coverage.py` for the current totals. Add `--refresh` to regenerate the subsystem table from the individual rows. Phase I uses A–J, M, N, O and Q. Phase II uses K, L and P as a proxy for craftsmanship. Mixed requirements retain their original sections. R contributes to the full weighted roadmap only. The later dated and stopped entries below are historical.

Image opacity, PDF creation and offline OCR have implementation evidence with remaining UI checks. No new verified rows. See PROGRESS.md for format limitations and commands.

Baseline da2a784. Each section shares its implementation or target path and prior evidence in PROGRESS.md. An open row requires finishing the named behavior and demonstrating it end to end on representative inputs. In progress includes partial coverage. A dash means no sufficient evidence recorded. Verified counts toward implementation alongside Implemented but unverified. Each section splits its weight equally across its rows. Run python3 scripts/coverage.py for totals. Release requires all security, device, packaging, license and compatibility gates. Preserve compatibility paths and GPL-3.0-or-later. No stable release or public APK until gates pass.


Execution priority changed to daily reading, presentation, interface, Pocket and continuity (P0), then Spaces, files and search (P1), then advanced authoring (P2). All original requirements remain.

Daily-driver continuation is tracked in [DAILY_DRIVER.md](DAILY_DRIVER.md). Of 59 equally weighted daily requirements, 59 are implemented (100.0%) and 31 have representative verification (52.5%). No item is partial; 28 implemented items remain in I because representative device, cross-network or fidelity evidence is still missing. The earlier daily-driver delivery added extended native slide shapes/connectors/arrowheads/italic/equations and layout backgrounds on desktop and Pocket, bounded legacy `.ppt` text import on desktop and Pocket, STUN mapping discovery with a configured TCP-port candidate, a self-hosted opaque relay with challenge-response v2 control authentication and desktop reconnect, Android network-change resync, durable interrupted provider-write recovery, Android reduced-motion snapping, reliable reader-page persistence across continuous/Pure transitions, and JobScheduler re-registration after updates or force-stop. Local focused checks, release builds, DEB extraction and signed in-place APK installation passed. On the final APK, physical phone checks inspected legacy `.ppt` text view and simple `.pptx` rendering; an untethered same-LAN pinned TLS session from `192.168.1.7` to isolated desktop peer `192.168.1.9` restored desktop page `2 / 3` and returned phone page `3 / 3` plus a new ink stroke to desktop SQLite. Earlier physical tests used an ADB forward; the final handoff used direct LAN. Real WAN relay/NAT traversal, interrupted provider-write recovery on device, rich paired-object rendering on the phone, divergent-conflict qualification, physical network-change resync and timed unattended periodic sync remain open. See PROGRESS.md for the current handoff.

### Phase I functional closure (continued) · 1 January 2027 · `development/prism-integration-1231`

Resumed from `c1001aa` and closed additional Phase I functional gaps without UI polishing, benchmarks, packaging, or installation:
- **PDF Studio Pro:** Added `pdf-create` (pure-Rust multi-page blank/text-seeded PDF-1.4 generator with A4/Letter/A3/Legal/WxH sizes) and `pdf-insert` (positional page insertion into an existing PDF via `qpdf`) wired in `src/pdf_tools.rs`, `src/main.rs`, and `ui/pdf_pro.h`, plus `Rotate page +90°` UI wiring in `ui/pdf_pro.h` and `Create blank PDF` in Android `PdfStudioScreen.kt`.
- **Creative Studio, Slides & ODF:** Added object `rotation`, `opacity`, `flipH`, and `flipV` controls and Cairo rendering in `ui/create/arrange.h`, `ui/create/render.h`, and `ui/create/model.h` (also fixed `model.h` to allow `locked` on Slides), and added ODP `<draw:frame>` layer export for Slides in `src/office/odf.rs` (updated export label in `ui/create/studio.h`).
- **Spaces 2.0 & Spotlight:** Added card z-order (`Bring to front` / `Send to back`) in `ui/canvas.h` and in-document Spotlight search for open Projects (`Docs`/`Slides`/`Sheets`/`Artboards`) and `Spaces` in `ui/spotlight.h`.
- **Checks:** `cargo check --locked`, `cargo build --locked`, `cargo test --locked --no-default-features --lib` (6 passed), `bash tests/genesis`, Android `compileReleaseKotlin --offline` (using `$HOME/Projects/Arovia/.runtime/sdk`), and CLI round-trip checks (`convert pdf-create`, `convert pdf-insert` via `qpdf`/`pdftotext`, and `convert odf-export` on layered Slides) passed. Full GTK UI, WAN, physical device qualification, certificate/NSS signing, and Windows/macOS target builds remain open.

### Phase I functional closure · 1 January 2027 · `development/prism-integration-1231`

Resumed from `cf1ec1e` and closed remaining Phase I functional gaps across desktop PDF Studio Pro (`compress`, `pdf-resize`, PDF multi-page `ocr`, `pdf-bookmarks-get`/`pdf-bookmarks-set` outline editor) and Slides object locking (`ui/create/studio.h`), building on `df90f7d`..`cf1ec1e` (Sheets text/date/lookup formulas, Docs alignment & header/footer page tokens, all-pages PNG export, desktop AcroForm filling, extended PDF links, Spaces multi-selection/sub-boards/rolling backups, PPTX multi-series charts, DOCX merged-cell tables & header shading, ODT tables, multi-peer trusted devices & revocation, batch rename, folder properties, engine diagnostics, and Android underline/strike). Compilation (`cargo check --locked`, `cargo build --locked`, Android `compileReleaseKotlin`) and CLI `pdf-resize`/`pdf-bookmarks` checks passed; full UI/device acceptance remains deferred per Phase I scope.

### Phase I stopped by request · 1 January 2027 · source `273ba37`

**Phase I estimated functional completion is 8.57% (24/280 scoped rows built).** No separate Phase I baseline was defined. For reproducibility this is an unweighted count of existing rows in A–J, M, N, O and Q, excluding the dedicated UI, motion, performance and release sections K, L, P and R. Mixed-scope rows and three blocked gestures stay in the denominator. Eight rows have strict verification, 16 more are implemented without verification, 253 remain partial and three are blocked. Remaining estimated functional scope is 91.43%. This estimate does not change strict acceptance criteria.

**Full roadmap implementation is 8.95/100 weighted and verification is 3.51/100 weighted.** Of 366 rows, 15 are verified, 16 implemented but unverified, 303 partial, 29 unimplemented and three blocked. This session added PDF overlays/backgrounds/split, Files grid/list and archives, recursive filename/path search, recursive-index failure tracking, Space folder/video cards, project printing, presenter notes, single-page double-tap zoom, movable guides, extra formula functions and related tests/builds without full UI or device qualification. Evidence and continuation are in PROGRESS.md. The separate daily-driver scope remains unchanged at 59/59 implemented and 31/59 verified.

### Historical packaging pause at `4e35b12` (desktop source `6e2f129`) · 31 December 2026

The full ledger includes recent PDF, Office, Sheets, Pocket, library and continuity work. Desktop connector editing advances a partial Spaces row. No acceptance changes or new functional checks in this packaging pass. The three blocked rows require physical pinch input. WAN, provider recovery and fidelity checks remain pending.

### Engineering snapshot · 1 January 2027

All 366 rows retain their original names and weights. Each row below has one disposition. Partial means In progress. Pending means Not implemented. Built includes Verified and Implemented but unverified only. Partial work receives no completion credit. Percentages within a subsystem use its own row count. Overall scores use the original section weights.

| Subsystem | Rows | Built | Verified | Verified rows | Built only | Partial | Blocked | Pending |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| A. Native foundation | 17 | 11.76% | 11.76% | 2 | 0 | 15 | 0 | 0 |
| B. Independent PDF engine and reader | 24 | 16.67% | 12.50% | 3 | 1 | 18 | 2 | 0 |
| C. Native Office engines | 19 | 0.00% | 0.00% | 0 | 0 | 19 | 0 | 0 |
| D. PRISM Docs | 17 | 5.88% | 0.00% | 0 | 1 | 16 | 0 | 0 |
| E. PRISM Slides | 18 | 5.56% | 0.00% | 0 | 1 | 17 | 0 | 0 |
| F. PRISM Sheets | 18 | 27.78% | 11.11% | 2 | 3 | 13 | 0 | 0 |
| G. Creative Studio and graphics | 14 | 14.29% | 0.00% | 0 | 2 | 12 | 0 | 0 |
| H. PDF Studio Pro | 19 | 42.11% | 0.00% | 0 | 8 | 11 | 0 | 0 |
| I. Spaces 2.0 | 26 | 3.85% | 0.00% | 0 | 1 | 25 | 0 | 0 |
| J. File management and Spotlight | 24 | 8.33% | 0.00% | 0 | 2 | 22 | 0 | 0 |
| K. Project Fluid — exceptional UI | 27 | 0.00% | 0.00% | 0 | 0 | 14 | 0 | 13 |
| L. Motion engineering | 18 | 5.56% | 5.56% | 1 | 0 | 14 | 0 | 3 |
| M. PRISM Pocket — Android | 27 | 0.00% | 0.00% | 0 | 0 | 26 | 1 | 0 |
| N. Connect and Continuity | 26 | 3.85% | 3.85% | 1 | 0 | 25 | 0 | 0 |
| O. Cross-platform architecture | 14 | 0.00% | 0.00% | 0 | 0 | 14 | 0 | 0 |
| P. Performance and system efficiency | 18 | 0.00% | 0.00% | 0 | 0 | 15 | 0 | 3 |
| Q. Security and reliability | 17 | 0.00% | 0.00% | 0 | 0 | 17 | 0 | 0 |
| R. Professional open-source release | 23 | 43.48% | 26.09% | 6 | 4 | 10 | 0 | 3 |
| **Weighted overall** | **366** | 9.87% | 3.51% | 15 | 23 | 303 | 3 | 22 |

## A. Native foundation (8) · `src/lib.rs`

Requirement | Status | Evidence and remaining work
---|---|---
Portable Rust core. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Clean boundaries between UI, engines and platform services. | In progress | src/transport.rs approved PR1 channel contract, standalone LAN adapter. ARCHITECTURE.md · host library check passed. More services need extraction
Portable document and workspace schemas. | In progress | —
Shared resource identities. | In progress | tests/project_assets.c · compressed SHA-256 resources shared across projects and prior revisions, GC, rollback and corrupt blobs tested. Other engines pending.
Efficient native rendering coordination. | In progress | —
Bounded background workers. | In progress | —
Priority scheduling and cancellation. | In progress | —
Safe C/Rust ownership boundaries. | In progress | ARCHITECTURE.md · host library check passed. More services need extraction
Transactional storage. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending
Asset deduplication and compression. | Verified | tests/project_assets.c · compressed SHA-256 resources shared across projects and prior revisions, GC, rollback and corrupt blobs tested. Other engines pending.
Incremental autosave. | In progress | —
Command-based undo/redo. | In progress | tests/project_history.c · reversible byte splices, bounded history, branch invalidation and page restoration. Cross-engine coverage pending.
Crash recovery. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending
Backward-compatible migrations. | In progress | tests/project_assets.c · compressed SHA-256 resources shared across projects and prior revisions, GC, rollback and corrupt blobs tested. Other engines pending.
Resource lifecycle management. | In progress | —
Capability-based engine discovery. | In progress | —
Safe parsing of untrusted files. | In progress | —

## B. Independent PDF engine and reader (7) · `ui/flow.h`

Requirement | Status | Evidence and remaining work
---|---|---
Persistent native PDF rendering. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Efficient visible-region and tile rendering. | In progress | —
Byte-budgeted caches. | In progress | —
Sharp adaptive rendering. | In progress | Device scale refinement, visible gaps before prefetch and reduced-resolution movement. High-DPI device check pending.
Smooth continuous vertical scrolling. | In progress | Frame-clock wheel input and immediate touchpad deltas. Six distinct wheel frames on a 620-page fixture. Hardware latency pending.
Professional right-edge scrollbar. | In progress | —
Maximum document viewport. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Correct mixed-size page geometry. | In progress | —
Fit width and fit page. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Cursor-centered zoom. | In progress | —
Touchpad pinch. | Blocked | Requires actual two-finger input
Physical Android pinch. | Blocked | Requires actual two-finger input
Smooth panning. | In progress | —
Double-tap zoom. | Implemented but unverified | ui/flow.h and ui/reading.h · continuous and single-page double-tap toggles 1x/2x at the tap point. Compiles; touch input unverified.
Accurate page indicators. | In progress | —
Thumbnail navigation. | In progress | —
Bookmarks. | In progress | Ctrl+D add/remove and GTK menu checked. Migration and large collections pending.
Reading-position restoration. | In progress | —
Text selection and copying. | Verified | GTK continuous drag, Ctrl+C and paste of Orbital mechanics on a generated 620-page PDF. Page-local selection only.
In-document search. | In progress | Bounded 32-page windows. GTK matched page 520 beyond 100,000 words. Oversized windows report failure.
Continuous-mode annotations. | Verified | Ubuntu GTK synthetic three-page reopen, two-column targeting, zoom, scroll, cancelled drag, page-specific undo/redo and single-page edits. tests/ink_history.c checks bounds.
Previous/next file navigation. | In progress | —
Previous/next page navigation. | In progress | —
Fullscreen and Pure Mode. | In progress | F5, previous page and Escape verified in GTK. Phone immersive PDF and PPTX tested.

## C. Native Office engines (12) · `src/office.rs`

Requirement | Status | Evidence and remaining work
---|---|---
Native document data model. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native presentation data model. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native spreadsheet data model. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
OOXML container and relationship handling. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Native DOCX import. | In progress | tests/word_pictures.py and tests/inline.c · DOCX sections, inline images, rectangular tables and independent reopen. Complex layout pending.
Native PPTX import. | In progress | tests/slides.py and tests/slides.c · editable text, rectangles, ellipses, four layouts and independent PPTX reopen. Masters and complex shapes pending.
Native XLSX import. | In progress | tests/typed_sheets.py · sparse typed XLSX round trip with openpyxl. Local shared formula expansion verified with mixed references and sparse ranges. Built-in and common custom date formats reopened in both calendar systems. Custom style fidelity pending.
Styles and themes. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Embedded images and resources. | In progress | tests/word_pictures.py and tests/native_office.py · inline Word and slide PNG/JPEG, shared media on export. Cropping and grouped transforms pending.
Text layout and typography. | In progress | —
Tables and charts. | In progress | tests/word_pictures.py · simple rectangular Word tables supported, merged tables reject import. Chart editing pending.
Formula parsing and evaluation. | In progress | tests/genesis.c and ui/create/formula.h · bounded local references across sparse grid, cycles, errors, recalculation and memoization. Cross-sheet scalar and aggregate references implemented, unverified.
Native rendering of supported imported content. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native editing of supported imported content. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native export and round-trip verification. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Explicit unsupported-feature reporting. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Preservation of unsupported content where feasible. | In progress | Optional embedded Office source recovers unedited bytes. Unsupported components are not merged into edited exports.
Optional legacy compatibility engines. | In progress | Sandboxed Office preview tested. Legacy conversion matrix pending
Engine health and diagnostics. | In progress | —

## D. PRISM Docs (7) · `ui/create/studio.h`

Requirement | Status | Evidence and remaining work
---|---|---
Rich WYSIWYG editor. | In progress | ui/create/caret.h · GTK page click, drag selection, Unicode caret and typing. Table editing still uses source rows.
Typography and paragraph controls. | In progress | Multiline alignment, heading and list replacement and nested emphasis. tests/inline.c and tests/layer_exchange.py cover four simultaneous styles and DOCX reopening. UI checks pending.
Headings, lists and alignment. | In progress | ui/create · test representative multi-page projects and exports
Pagination. | In progress | ui/create · test representative multi-page projects and exports
Custom page dimensions and margins. | In progress | tests/word_pictures.py and tests/inline.c · DOCX sections, inline images, rectangular tables and independent reopen. Complex layout pending.
Headers, footers and page numbers. | In progress | tests/word_pictures.py and tests/inline.c · DOCX sections, inline images, rectangular tables and independent reopen. Complex layout pending.
Tables, charts and equations. | In progress | tests/word_pictures.py · simple rectangular Word tables supported, merged tables reject import. Chart editing pending.
Image insertion and manipulation. | In progress | tests/word_pictures.py and tests/inline.c · DOCX sections, inline images, rectangular tables and independent reopen. Complex layout pending.
Custom backgrounds and image opacity. | In progress | —
Document templates. | In progress | ui/create/templates.h · built-in starters plus named local templates saved from the current project and offered in Create. UI unverified.
Comments and links. | In progress | Page-level comments and HTTPS sources survive two-page DOCX round trip. Inline anchors and threads pending.
Document outline. | In progress | ui/create/outline.h · GTK heading list inspected. Navigation across overflow pages needs further verification.
Reliable undo/redo. | In progress | —
Autosave and recovery. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending
Print and export. | Implemented but unverified | Studio export formats plus Print action renders all pages to a temporary PDF and opens GtkPrintDialog. Compiles; GTK print unverified.
Editable native storage. | In progress | —
Supported DOCX interoperability. | In progress | tests/word_pictures.py and tests/inline.c · DOCX sections, inline images, rectangular tables and independent reopen. Complex layout pending.

## E. PRISM Slides (7) · `ui/create/studio.h`

Requirement | Status | Evidence and remaining work
---|---|---
Native slide creation and editing. | In progress | —
Slide thumbnails and reordering. | In progress | ui/create/studio.h · sidebar Slides strip renders each page thumbnail with jump and per-slide move earlier/later controls alongside the toolbar reorder buttons. UI unverified.
Slide duplication. | In progress | ui/create · test representative multi-page projects and exports
Templates and master layouts. | In progress | tests/slides.py and tests/slides.c · editable text, rectangles, ellipses, four layouts and independent PPTX reopen. Named reusable slide templates saved locally and offered in Create. Masters and complex shapes pending.
Text boxes and typography. | In progress | ui/create/slide_import.h and src/office/slides.rs · size, bold, italic, alignment, ink and fill apply to new and imported text objects and survive PPTX. UI unverified.
Image and shape editing. | In progress | tests/slides.py and tests/slides.c · editable text, rectangles, ellipses, four layouts and independent PPTX reopen. Masters and complex shapes pending.
Tables, charts and equations. | In progress | Editable table matrices and single-series column charts with PPTX exchange. Linear-notation equation insertion with presets in Docs and Slides; equation marker survives native PPTX metadata. Richer chart types and typeset equation fidelity pending.
Custom backgrounds. | In progress | Page colour picker and persisted slideBackground. Interchange and visual checks pending.
Object layers and grouping. | In progress | Named groups, group move and resize checked against locked members and page bounds. Group and equation metadata survive native PPTX round trip through shape descriptions. Interaction unverified.
Alignment and distribution. | In progress | Group edges, centres and spacing on both axes. Interaction unverified.
Snap guides. | In progress | Configurable page grid and drag snapping. Dragged edges and centres snap to page and object edges/centres with visible pink guides. Interaction unverified.
Speaker notes. | In progress | tests/native_office.py · imported, changed and independently reopened. Separate presenter notes window added; presenter workflow unverified.
Presenter mode. | Implemented but unverified | ui/create/studio.h · presenter window shows current slide, next slide, elapsed time, speaker notes and previous/next controls; compiles, UI unverified.
Fullscreen presentation. | In progress | ui/create · test representative multi-page projects and exports
Slide transitions. | In progress | ui/create/slide_motion.h · snapshot/tick work in progress. Playback, interruption and reduced motion unverified.
Object animations and timings. | In progress | ui/create/slide_motion.h · object surface work started. Per-object timing and export pending.
PDF and image export. | In progress | PDF all pages, current-page PNG and SVG/print paths wired; all-pages PNG folder export pending.
Supported PPTX interoperability. | In progress | tests/slides.py and tests/slides.c · editable text, rectangles, ellipses, four layouts and independent PPTX reopen. Masters and complex shapes pending.

## F. PRISM Sheets (7) · `ui/create/sheet.h`

Requirement | Status | Evidence and remaining work
---|---|---
Efficient virtualized grid. | In progress | GTK viewport jump to AA5000 and dependent edit verified, XFD1048576 round trip. Sustained large workbook benchmarks pending.
Multiple sheets. | In progress | Installed XLSX, two sheets. Verify sheet renaming and cross-sheet dependencies
Cell and range selection. | In progress | GTK selection and bounded range operations in tests/genesis.c. Touch selection pending.
Keyboard editing. | In progress | GTK live edit and jump to AA5000 passed. Full shortcut coverage pending.
Clipboard operations. | In progress | tests/genesis.c · bounded TSV, literal formulas, out-of-range paste rejection. OS clipboard interaction pending.
Cell formatting. | In progress | ui/create/sheet_styles.h and src/office/sheet_styles.rs · emphasis, fill and number styles in progress. openpyxl verified bold, fill, decimal, percent and two date systems. Arbitrary formats pending.
Common formula library. | In progress | Arithmetic, comparisons, percentage, IF, logical, aggregates and added PI, EXP, LN, LOG10, SIGN, TRUNC, CEILING, FLOOR, ROUNDUP/DOWN, trigonometric, RADIANS and DEGREES synced across desktop C, Rust allowlist and Android. Numeric samples checked; text, dates and lookup functions pending.
Dependency tracking. | In progress | tests/genesis.c and ui/create/formula.h · bounded local references across sparse grid, cycles, errors, recalculation and memoization. Cross-sheet scalar and aggregate references implemented, unverified.
Automatic recalculation. | Verified | tests/genesis.c and ui/create/formula.h · bounded local references across sparse grid, cycles, errors, recalculation and memoization. Cross-sheet scalar and aggregate references implemented, unverified.
Formula error handling. | In progress | tests/genesis.c and ui/create/formula.h · bounded local references across sparse grid, cycles, errors, recalculation and memoization. Cross-sheet scalar and aggregate references implemented, unverified.
Cycle detection. | Verified | tests/genesis.c and ui/create/formula.h · bounded local references across sparse grid, cycles, errors, recalculation and memoization. Cross-sheet scalar and aggregate references implemented, unverified.
Sorting and filtering. | In progress | ui/create/sheet_ops.h · selected-row sorting and filtering checkpointed. Formula movement intentionally restricted. Verify range integrity.
Freeze panes. | Implemented but unverified | Desktop grid selection, scrolling, hit testing and XLSX pane exchange.
Row and column operations. | Implemented but unverified | Insert and delete with transactional formula rewriting. Refuse removal of referenced endpoints or unsupported expressions.
Charts. | In progress | Desktop linked label and value ranges, line and column charts, PDF and XLSX support. One to six adjacent series with a common label column, two-series XLSX round trip checked. Imported styling, non-adjacent ranges and UI verification pending.
CSV interoperability. | In progress | tests/typed_sheets.py · sparse CSV and literal text. Large output rectangles capped.
Supported XLSX interoperability. | In progress | tests/typed_sheets.py · sparse typed XLSX round trip with openpyxl. Local shared formula expansion verified with mixed references and sparse ranges. Built-in and common custom date formats reopened in both calendar systems. Custom style fidelity pending.
Print and PDF export. | Implemented but unverified | PDF export via Studio; Print renders all sheets to temporary PDF for GtkPrintDialog. Compiles; GTK print unverified.

## G. Creative Studio and graphics (4) · `ui/create/pictures.h`

Requirement | Status | Evidence and remaining work
---|---|---
Native artboards. | In progress | —
Custom canvas dimensions. | In progress | Current or all pages, 180–1600 points. PDF and PNG use page dimensions. Pointer and output verification pending.
Text, images and vector objects. | In progress | —
Layers and grouping. | In progress | Named groups, group movement, resizing and geometry edits checked against locked members and page bounds. Interaction checks pending.
Object locking. | In progress | Art object lock prevents transforms, text edits, stacking and deletion. Interaction pending.
Crop, rotate, resize and flip. | In progress | —
Image opacity. | Implemented but unverified | Picture adjustment and object dialogs use 0–100 percent. Cairo and Office output now apply opacity once. tests/layer_exchange.py checked masked PNG alpha in PPTX and ODP. GTK reopen pending.
Brightness and contrast. | In progress | Project parameters, Cairo preview and Office PNG export. Colour fidelity pending.
Non-destructive effects. | In progress | Source pixels retained for ellipse, diamond and rounded masks, grayscale, opacity, crop and tone changes. Reopen and export evidence pending.
Custom backgrounds. | In progress | Page colour picker and persisted slideBackground. Interchange and visual checks pending.
Rulers, guides and snapping. | Implemented but unverified | Page grid interval, coordinate labels, drag snapping, object/page alignment guides and persistent movable vertical/horizontal guides with undo. Compiles; pointer interaction unverified.
Reliable transformations. | In progress | ui/create · test representative multi-page projects and exports
Templates. | In progress | ui/create/templates.h · named local artboard templates can be saved and reopened from Create. UI unverified.
PNG, SVG and PDF exports where appropriate. | In progress | SVG current artboard added alongside PNG and PDF. Output fidelity unverified.

## H. PDF Studio Pro (6) · `ui/studio.h`

Requirement | Status | Evidence and remaining work
---|---|---
PDF creation. | Implemented but unverified | Blank and Unicode text-seeded pages, 1–200 pages, named or custom sizes. tests/pdf_ocr.sh checked Unicode extraction and rejection of overflow. GTK interaction pending.
Images to PDF. | In progress | Rust JPEG and PNG path on desktop and portable CLI. Two RGBA pages and masks passed structural checks. Other formats use desktop compatibility path.
Merge and split. | Implemented but unverified | merge via qpdf and split into chunked page PDFs into a new folder; split CLI checked with qpdf. GTK control unverified.
Extract and insert pages. | In progress | GTK PDF Studio and Pocket insert and extract. tests/pdf_outline.py verified primary outline page targets after insertion. UI checks pending.
Reorder and duplicate. | In progress | Page selection supports reverse and repeated page ranges. Pocket also duplicates single pages. Device and UI checks pending.
Replace, rotate and crop. | In progress | qpdf page rotation and selective CropBox verified. See tests/daily_pdf.py. Replacement regression still open.
Resize and compression. | In progress | See PROGRESS.md and tests/workflows.py. Expand representative workloads
Text and image overlays. | Implemented but unverified | src/pdf_overlay.rs, src/pdf_tools.rs and ui/pdf_pro.h · per-page text and image stamps with position, size, colour, italic and opacity; CLI output checked with qpdf/pdftotext. UI unverified.
Watermarks and backgrounds. | Implemented but unverified | Existing watermark plus per-page solid colour underlay with opacity; background CLI output checked. Mixed-size visual check and UI unverified.
Page numbering. | Implemented but unverified | Desktop position and prefix export, unverified.
Metadata and bookmarks. | In progress | Info editor and nested outlines in GTK. tests/pdf_outline.py checked nesting and invalid indices. Pocket outlines remain flat.
Links. | In progress | PDF Studio adds internal page or HTTPS regions to a copy. Worker added, listed, retargeted and removed links on a copy, rejected a stale revision and preserved a second HTTPS link. GTK navigation and other destination types pending.
Password protection. | In progress | Desktop qpdf and Pocket PDFBox AES-256. Interoperability and security review outstanding.
Forms and form filling. | In progress | Pocket AcroForm text, choices and buttons. XFA excluded. Unverified.
Offline OCR where supported. | Implemented but unverified | Desktop text and flattened searchable PDF copies with installed Tesseract models. tests/pdf_ocr.sh checked both pages and missing model rejection. English OCR misread π. GTK interaction pending.
Print. | Implemented but unverified | GTK print dialog for the source PDF. Local ink must be exported first.
Visual signatures. | Implemented but unverified | Typed signature text and PNG/JPEG drawn-signature overlays through PDF Studio Pro controls and workers. Compiles; UI unverified.
Certificate signing and validation where supported. | In progress | Poppler CAdES signing and offline reports wired. NSS database unavailable here. Credentialed workflow unverified.
Verified secure redaction. | In progress | Pixel removal with image-only reconstruction for selected regions on one page. Security qualification pending.

## I. Spaces 2.0 (6) · `ui/canvas.h`

Requirement | Status | Evidence and remaining work
---|---|---
Professional infinite canvas. | In progress | —
Smooth pan and anchored zoom. | In progress | —
Responsive resource cards. | In progress | —
No title/thumbnail overlap. | In progress | ui/card_links.h and tests/card_links.c · relinking and page targets, tests/office.py distinguishes PDF and slide thumbnails. Full UI interaction pending.
PDF and PPT previews. | In progress | ui/card_links.h and tests/card_links.c · relinking and page targets, tests/office.py distinguishes PDF and slide thumbnails. Video frame previews and folder cards added; full UI interaction pending.
Images, videos and folder cards. | Implemented but unverified | ui/canvas.h and src/main.rs · folder picker/cards, video cards and ffmpeg frame previews. Compiles; GTK/video interaction unverified.
Rich editable notes. | In progress | ui/card_links.h and tests/card_links.c · relinking and page targets, tests/office.py distinguishes PDF and slide thumbnails. Full UI interaction pending.
Specific page and slide references. | In progress | ui/card_links.h and tests/card_links.c · relinking and page targets, tests/office.py distinguishes PDF and slide thumbnails. Full UI interaction pending.
Direct opening of linked resources. | In progress | ui/card_links.h and tests/card_links.c · relinking and page targets, tests/office.py distinguishes PDF and slide thumbnails. Full UI interaction pending.
Drag-and-drop imports. | In progress | Existing GTK drop handler links local files at canvas coordinates. External provider coverage pending.
Multi-selection. | In progress | ui/canvas.h Shift-click, marquee, selection alignment and spacing. tests/board_view.c checked locked geometry and internal edge duplication. GTK interaction pending.
Nested grouping. | In progress | Collection paths and Shift-drag descendants. Pointer qualification pending.
Frames and sections. | In progress | Named frames follow grouped cards on desktop and Pocket. Independent frame geometry pending.
Layers and locking. | In progress | —
Resizing. | In progress | ui/canvas.h · card resize work checkpointed. Verify pointer and undo behavior.
Connection handles. | In progress | Desktop Connect mode exposes clickable card ports. Manual side selection pending.
Curved connectors and arrows. | In progress | Desktop curves, arrows, label editing and removal. Pocket draws directed curves and separates reciprocal labels. Exchange unverified.
Edge labels. | In progress | Directed Pocket and GTK editor, persistent JSON and portable exchange. Round trip pending.
Drawing and annotations. | In progress | —
Minimap. | In progress | ui/board_view.h · bounds and miniature view checkpointed. Verify navigation and negative positions.
Fit-to-content. | In progress | ui/board_view.h · board bounds and fit work checkpointed, interaction unverified.
Spatial indexing and viewport culling. | In progress | —
Hierarchical workspaces. | In progress | Pocket parent and child boards. Portable nesting pending.
Portable workspace bundles. | In progress | GTK and Pocket v1 ZIP import/export, Connect snapshots. Nested references pending. Cross-device behavior unverified.
Missing-resource relinking. | In progress | ui/card_links.h and tests/card_links.c · relinking and page targets, tests/office.py distinguishes PDF and slide thumbnails. Full UI interaction pending.
Backup and recovery. | In progress | Desktop snapshot and undoable restore, Pocket snapshot recovery into a separate board, plus portable copies. Automatic recovery pending.

## J. File management and Spotlight (5) · `ui/browser.h`

Requirement | Status | Evidence and remaining work
---|---|---
Professional file browser. | In progress | —
Grid and list views. | Implemented but unverified | ui/browser.h · shared selection GtkListView/GtkGridView stack, toolbar layout toggle and persisted preference. Compiles; GTK interaction unverified.
Efficient directory virtualization. | In progress | —
Quick Look. | In progress | ui/file_actions.h, ui/quick_look.h and tests/files.c · GTK adjacent text previews and two-file copy passed. Folder transfer, Trash restore and wider format coverage pending.
Folder breadcrumbs. | In progress | Desktop clickable segments in ui/home.h.
Favorites. | In progress | Pin folder with GTK sidebar list.
Multi-selection. | In progress | ui/file_actions.h, ui/quick_look.h and tests/files.c · GTK adjacent text previews and two-file copy passed. Folder transfer, Trash restore and wider format coverage pending.
Copy, move and rename. | In progress | ui/file_actions.h, ui/quick_look.h and tests/files.c · GTK adjacent text previews and two-file copy passed. Folder transfer, Trash restore and wider format coverage pending.
Bulk operations. | In progress | Desktop recursive staged folder copy rejects links and collisions. Pocket selection, ZIP, copy, move, link, sync and recovery. ui/file_actions.h, ui/quick_look.h and tests/files.c · GTK adjacent text previews and two-file copy passed. Folder transfer, Trash restore and wider format coverage pending.
Safe trash and restore. | In progress | Desktop GIO trash enumeration and original-path restoration unverified. ui/file_actions.h, ui/quick_look.h and tests/files.c · GTK adjacent text previews and two-file copy passed. Folder transfer, Trash restore and wider format coverage pending.
File properties. | In progress | ui/file_actions.h, ui/quick_look.h and tests/files.c · GTK adjacent text previews and two-file copy passed. Folder transfer, Trash restore and wider format coverage pending.
Drag-and-drop. | In progress | GTK row drag provider and file-list drop target.
Open With integration. | In progress | System app chooser from GTK file selection.
Adjacent-file navigation. | In progress | ui/file_actions.h, ui/quick_look.h and tests/files.c · GTK adjacent text previews and two-file copy passed. Folder transfer, Trash restore and wider format coverage pending.
Archive support. | In progress | Desktop list/extract plus selected-folder ZIP creation and staged extraction actions; Pocket ZIP selection export. Other formats pending.
Actual content indexing. | In progress | Pocket on-demand local PDF, DOCX, XLSX, PPTX search. ui/index.h · text, DOCX and PDF matched. Improve coverage and navigation.
Filename/path search. | Implemented but unverified | ui/spotlight.h · bounded recursive walk (depth 6, 12000 entries) matches names and relative paths and shows relative location. Compiles; GTK interaction unverified.
Current-document search. | In progress | —
Spaces and notes search. | In progress | —
Annotation search. | In progress | —
Command palette. | In progress | Spotlight command list via Ctrl+K.
Search-result snippets. | In progress | Indexed FTS, project, Space, note and annotation snippets plus relative paths for recursive filesystem results. UI unverified.
Direct result-location navigation. | In progress | GTK Spotlight routes project hits to pages, objects, notes and cells, and Space hits to cards. SQL checks passed. UI unverified.
Incremental indexing and stale-result cleanup. | In progress | tests/index_content.py checked failed-file recovery, unchanged recursion and same-mtime replacement. Refresh older roots to migrate.

## K. Project Fluid — exceptional UI (4) · `ui/style.h`

Requirement | Status | Evidence and remaining work
---|---|---
Coherent premium design system. | Not implemented | —
Refined typography. | In progress | —
Consistent iconography. | Not implemented | —
Appropriate spacing and proportions. | In progress | —
Compact title bar. | Not implemented | —
Professional tabs. | Not implemented | —
Maximum content viewport. | Not implemented | —
Optional expanded/icon-only/hidden sidebar. | In progress | —
Independent collapsible panels. | Not implemented | —
Floating contextual controls. | Not implemented | —
Premium dialogs and menus. | In progress | —
Professional loading states. | Not implemented | —
Useful error states. | Not implemented | —
Accessible empty states. | Not implemented | —
Appearance Studio. | In progress | —
Light, dark and system appearance. | In progress | —
Burgundy Noir. | In progress | ui/style.h desktop palette and controls. Cross-screen and Pocket consistency pending.
Smoky purple. | In progress | ui/style.h desktop palette and controls. Cross-screen and Pocket consistency pending.
Espresso brown. | In progress | ui/style.h desktop palette and controls. Cross-screen and Pocket consistency pending.
Graphite. | In progress | ui/style.h desktop palette and controls. Cross-screen and Pocket consistency pending.
Frosted ivory. | In progress | ui/style.h desktop palette and controls. Cross-screen and Pocket consistency pending.
Adjustable tint and transparency. | In progress | ui/style.h desktop palette and controls. Cross-screen and Pocket consistency pending.
Native compositor blur where supported. | Not implemented | —
Efficient simulated materials elsewhere. | In progress | —
High contrast and reduced motion. | In progress | —
Responsive small-screen layouts. | Not implemented | —
Consistent desktop/mobile visual identity. | Not implemented | —

## L. Motion engineering (3) · `ui/motion_math.h`

Requirement | Status | Evidence and remaining work
---|---|---
Reusable motion system. | In progress | —
Elastic navigation with independently moving edges. | In progress | —
Smooth spring settling. | In progress | Omni frame observations in PROGRESS.md · complete remaining control states
Interruptible animations. | In progress | Omni frame observations in PROGRESS.md · complete remaining control states
Rapid-click retargeting. | In progress | Omni frame observations in PROGRESS.md · complete remaining control states
No duplicate selection backgrounds. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Elastic Android navigation. | In progress | —
Sidebar expansion and collapse. | In progress | —
Tab transitions. | In progress | ui/tab_motion.h frame-clock indicator. Interruption and reduced-motion acceptance pending.
Segmented controls. | Not implemented | —
Popover transitions. | Not implemented | —
Contextual toolbar motion. | In progress | —
Dialog transitions. | Not implemented | —
Pure Mode transitions. | In progress | —
Responsive canvas interaction. | In progress | —
Frame-clock-based updates. | In progress | Omni frame observations in PROGRESS.md · complete remaining control states
Reduced-motion support. | In progress | —
Actual rendered-motion verification. | In progress | —

## M. PRISM Pocket — Android (8) · `apps`

Requirement | Status | Evidence and remaining work
---|---|---
Complete touch-first redesign. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Edge-to-edge interface. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Premium bottom navigation. | In progress | —
Proper native sheets and dialogs. | In progress | —
Consistent PRISM branding. | In progress | —
Native storage access. | In progress | —
File browsing. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Open With and share integration. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Professional PDF reader. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Physical pinch and pan. | Blocked | Requires actual two-finger input
Pure Mode. | In progress | —
Annotations. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Image viewing and editing. | In progress | —
Media playback. | In progress | —
Supported Office viewing. | In progress | Physical PPTX swipe and ink passed. Simplified rendering. Binary PPT opens in a bounded text-only view; device check pending.
Document scanning. | In progress | Camera2, automatic/manual capture, gallery, page editing, bundled OCR, searchable PDF, sharing and queued sync integrated. Physical operation unverified.
PDF creation and utilities. | In progress | Pocket creation and insertion, ordered repeated ranges, searchable export. Device acceptance pending.
Notes and drawing. | In progress | Notebook.kt and tests/NotebookChecks.kt · history, recovery and bounded UTF-8 import. Signed device UI observed. Recovery interaction and drawing still pending.
Spaces. | In progress | SpacesScreen.kt · cards, nested boards, note editing, page targets and relinking integrated. Bundles and device qualification open.
Practical native authoring. | In progress | OfficeScreens.kt · DOCX, XLSX and CSV subset. Rich round-trip fidelity open.
Device pairing. | In progress | —
File transfers. | In progress | —
Offline functionality. | In progress | Notebook.kt · installed archive and restore passed. Search, export and persistence tests pending
Rotation and responsive layouts. | In progress | —
Accessibility. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Efficient Compose state management. | In progress | —
Physical-device verification. | In progress | Signed replacement, APK byte match, PDF/PPTX swipe, undo/redo and continuity checks passed. Physical pinch remains open.

## N. Connect and Continuity (6) · `src/connect.rs`

Requirement | Status | Evidence and remaining work
---|---|---
Authenticated QR pairing. | In progress | —
Trusted-device management. | In progress | Desktop registry, per-peer labels, new invitation for each pairing, one desktop pairing in Pocket. tests/wireless.py --paths-only covered two credentials locally. Device UI pending.
Device revocation. | In progress | Desktop revoke, restore and removal checked with loopback PS3. Mid-transfer and on-device acceptance pending.
Local network discovery. | In progress | Untrusted UDP hints during invitation. Discovery on Wi-Fi unverified.
Manual connection fallback. | In progress | —
Bidirectional transfers. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Multi-file transfers. | In progress | Explicit ZIP bundles. Desktop integrity checked. Mobile end-to-end batch pending.
Folder transfers. | In progress | Desktop ZIP and Pocket SAF selection. Physical ADB folder sync passed.
Streaming large files. | In progress | PR1 temporary sessions only. See docs/CONNECT_PROTOCOL.md for limits
Transfer cancellation. | In progress | Pocket foreground cancellation and job cancellation between chunks. Blocking calls can delay cancellation. Device evidence pending.
Resume after interruption. | In progress | PR2 matching and mismatched prefix checks passed. Physical retry still pending.
Integrity verification. | In progress | PR1 and PR2 digest checks. See tests/connect_resume.py and DAILY_DRIVER.md.
Safe receive destinations. | In progress | PR1 temporary sessions only. See docs/CONNECT_PROTOCOL.md for limits
Transfer history. | In progress | Desktop and Pocket paired transfer journals with revision recovery. Temporary transfer history open.
Duplicate handling. | In progress | —
Different-network connectivity. | In progress | Private VPN address support. No configured pair available for verification.
Authenticated internet P2P. | In progress | PR2W with explicit endpoint and pinned invitation approval, requires preconfigured port mapping. No WAN evidence.
NAT traversal. | In progress | STUN discovery and configured candidates. Automatic traversal and WAN acceptance open.
Encrypted relay fallback where configured. | In progress | Authenticated relay v2 with inner pinned TLS. WAN qualification open.
Network-change recovery. | In progress | Pocket network callback and scheduled retry. Device verification open.
Direct-to-Space sharing. | In progress | Opt-in card creation after direct receipt on both hosts. Peer interaction and library delivery pending.
Explicit clipboard sharing. | In progress | Opt-in text payload up to 64 KiB. End-to-end pending.
Reading-position handoff. | In progress | Matching document SHA-256 and explicit Continue. Physical PDF restore passed over USB tunnel.
Annotation handoff. | In progress | Physical phone to GTK 32-point stroke persisted. Current page only. Existing local ink retained.
Selective workspace synchronization. | In progress | Connect filters exact paths and subtrees on both peers and the provider bridge. Loopback manifest checks passed. Provider and unmetered-device acceptance pending.
Stable revisions and conflict preservation. | In progress | Divergent files preserved as siblings on real phone. No general revision graph.

## O. Cross-platform architecture (3) · `src/platform`

Requirement | Status | Evidence and remaining work
---|---|---
OS-independent core engines. | In progress | ARCHITECTURE.md · host library check passed. More services need extraction
Portable storage paths. | In progress | —
Portable file-format schemas. | In progress | —
Platform-specific sandbox adapters. | In progress | —
Dynamic executable discovery. | In progress | —
Platform-specific filesystem services. | In progress | —
Portable networking protocols. | In progress | —
Portable design tokens and motion models. | In progress | —
Conditional platform capabilities. | In progress | ARCHITECTURE.md · host library check passed. More services need extraction
Separated compilation and packaging. | In progress | ARCHITECTURE.md · host library check passed. More services need extraction
Extensible Windows integration. | In progress | Portable command host and user data locations. Target compilation and native shells pending.
Extensible macOS integration. | In progress | Portable command host and user data locations. Target compilation and native shells pending.
Extensible Linux distribution packaging. | In progress | ARCHITECTURE.md · host library check passed. More services need extraction
Accurate PORTABILITY.md. | In progress | README.md and PORTABILITY.md · Linux and Android only

## P. Performance and system efficiency (3) · `tests/bench.py`

Requirement | Status | Evidence and remaining work
---|---|---
Responsive startup. | In progress | —
No recurring UI-thread stalls. | Not implemented | —
Efficient visible-page rendering. | In progress | —
Smooth scrolling. | In progress | —
Smooth gesture handling. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Priority-based background operations. | In progress | —
Cancellation of obsolete requests. | In progress | See PROGRESS.md and tests/workflows.py. Expand representative workloads
Memory-budgeted caches. | In progress | —
Efficient image storage. | In progress | —
Efficient document serialization. | In progress | —
Large-document handling. | Not implemented | —
Responsive large canvases. | In progress | —
Efficient tab lifecycle. | In progress | —
Controlled idle CPU usage. | In progress | —
Controlled memory growth. | Not implemented | —
Efficient Android rendering. | In progress | —
Measured transfer throughput. | In progress | —
Representative performance benchmarks. | In progress | See PROGRESS.md and tests/workflows.py. Expand representative workloads

## Q. Security and reliability (2) · `SECURITY.md`

Requirement | Status | Evidence and remaining work
---|---|---
Untrusted file parsing protections. | In progress | —
Archive traversal protections. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
Bounded decompression. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
External-content protections. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
No automatic execution of Office macros. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
Safe temporary files. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
Atomic saves. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
Appropriate file overwrite protections. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
Database recovery. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending
Scoped permissions. | In progress | —
Secure credential handling. | In progress | Linux relay uses Secret Service with session fallback. Pocket pairing uses Android Keystore AES-GCM with readback before removing legacy preferences. Real vault lifecycle and migration evidence pending.
Sandboxed compatibility engines. | In progress | —
Safe network authorization. | In progress | PR1 temporary sessions only. See docs/CONNECT_PROTOCOL.md for limits
Resource exhaustion protections. | In progress | SECURITY.md and tests/native_office.py · expand hostile inputs and crash tests
Android permission handling. | In progress | —
Useful diagnostics. | In progress | —
Accessible recovery behavior. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending

## R. Professional open-source release (2) · `scripts/package-deb`

Requirement | Status | Evidence and remaining work
---|---|---
Existing Git history retained. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Meaningful Conventional Commits. | Verified | git log from da2a784
Accurate README. | In progress | —
Actual product screenshots. | Verified | docs/screenshots/zenith-sheets.png · synthetic installed grid
Demo recordings where appropriate. | Not implemented | —
Contribution guide. | Implemented but unverified | CONTRIBUTING.md · check clean onboarding
Architecture documentation. | In progress | —
Security policy. | Implemented but unverified | SECURITY.md · check reporting process
Code of conduct. | Verified | CODE_OF_CONDUCT.md
Issue and PR templates. | Verified | .github/ISSUE_TEMPLATE and pull_request_template.md
Accurate compatibility matrix. | In progress | README.md and PORTABILITY.md · Linux and Android only
Roadmap. | Implemented but unverified | ROADMAP.md and CHANGELOG.md · release review pending
Changelog. | Implemented but unverified | ROADMAP.md and CHANGELOG.md · release review pending
Reproducible builds. | In progress | —
Clean dependency resolution. | In progress | scripts/package-deb and scripts/notices.py · local Ubuntu package passed. Android attribution gate pending
License attribution. | In progress | —
SBOM. | In progress | scripts/package-deb and scripts/notices.py · local Ubuntu package passed. Android attribution gate pending
Effective CI. | In progress | —
Verified release artifacts. | In progress | scripts/package-deb and scripts/notices.py · local Ubuntu package passed. Android attribution gate pending
SHA256 checksums. | Verified | Downloads/PRISM-zenith.sha256 · both artifacts matched
Semantic versions and tags. | In progress | —
GitHub Releases. | Not implemented | —
Beginner-friendly contribution opportunities. | Not implemented | —

### Functional integration addendum
The weighted 366-row snapshot is 5.27% implemented and 3.51% accepted. Subsequent additions are tracked separately and receive no new acceptance credit from compilation. Desktop sheet shifts, home changes, platform contracts, watermark, numbering, Info metadata and AES-256 export/unlock are implemented but unverified end to end. Certificate workflows, secure redaction qualification, broader fidelity, WAN, motion, performance, accessibility, distribution and earlier open requirements remain in scope.

OpenDocument addition · Implemented but unverified content-copy workflows for ODT, ODP and ODS in src/office/odf.rs. Full styling, layouts, embedded resources and comprehensive formula exchange remain partial. No independent interoperability acceptance claimed.
