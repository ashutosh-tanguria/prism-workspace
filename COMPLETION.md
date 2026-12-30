# Zenith acceptance ledger

Baseline da2a784. Each section shares its implementation or target path and prior evidence in PROGRESS.md. An open row requires finishing the named behavior and demonstrating it end to end on representative inputs. In progress includes partial coverage. A dash means no sufficient evidence recorded. Verified counts toward implementation alongside Implemented but unverified. Each section splits its weight equally across its rows. Run python3 scripts/coverage.py for totals. Release requires all security, device, packaging, license and compatibility gates. Preserve compatibility paths and GPL-3.0-or-later. No stable release or public APK until gates pass.


## A. Native foundation (8) · `src/lib.rs`

Requirement | Status | Evidence and remaining work
---|---|---
Portable Rust core. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Clean boundaries between UI, engines and platform services. | In progress | ARCHITECTURE.md · host library check passed. More services need extraction
Portable document and workspace schemas. | In progress | —
Shared resource identities. | Not implemented | —
Efficient native rendering coordination. | In progress | —
Bounded background workers. | In progress | —
Priority scheduling and cancellation. | In progress | —
Safe C/Rust ownership boundaries. | In progress | ARCHITECTURE.md · host library check passed. More services need extraction
Transactional storage. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending
Asset deduplication and compression. | In progress | tests/native_office.py · PPTX shares identical PNGs. Native project asset store pending.
Incremental autosave. | In progress | —
Command-based undo/redo. | In progress | —
Crash recovery. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending
Backward-compatible migrations. | Not implemented | —
Resource lifecycle management. | In progress | —
Capability-based engine discovery. | In progress | —
Safe parsing of untrusted files. | In progress | —

## B. Independent PDF engine and reader (7) · `ui/flow.h`

Requirement | Status | Evidence and remaining work
---|---|---
Persistent native PDF rendering. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Efficient visible-region and tile rendering. | In progress | —
Byte-budgeted caches. | In progress | —
Sharp adaptive rendering. | In progress | —
Smooth continuous vertical scrolling. | In progress | —
Professional right-edge scrollbar. | In progress | —
Maximum document viewport. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Correct mixed-size page geometry. | In progress | —
Fit width and fit page. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Cursor-centered zoom. | In progress | —
Touchpad pinch. | Blocked | Requires actual two-finger input
Physical Android pinch. | Blocked | Requires actual two-finger input
Smooth panning. | In progress | —
Double-tap zoom. | In progress | —
Accurate page indicators. | In progress | —
Thumbnail navigation. | In progress | —
Bookmarks. | Not implemented | —
Reading-position restoration. | In progress | —
Text selection and copying. | In progress | —
In-document search. | In progress | —
Continuous-mode annotations. | Not implemented | —
Previous/next file navigation. | In progress | —
Previous/next page navigation. | In progress | —
Fullscreen and Pure Mode. | In progress | —

## C. Native Office engines (12) · `src/office.rs`

Requirement | Status | Evidence and remaining work
---|---|---
Native document data model. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native presentation data model. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native spreadsheet data model. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
OOXML container and relationship handling. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Native DOCX import. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Native PPTX import. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Native XLSX import. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Styles and themes. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Embedded images and resources. | In progress | src/office/pictures.rs · slide PNG round trip passed. Add DOCX drawings, crop and grouped transforms.
Text layout and typography. | In progress | —
Tables and charts. | Not implemented | —
Formula parsing and evaluation. | In progress | tests/genesis.c · A1:H20 dependency walk, changed inputs, cycle and divide errors. Larger grids pending
Native rendering of supported imported content. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native editing of supported imported content. | In progress | src/office and ui/create · native subset in README. Full styles, assets and complex layouts pending
Native export and round-trip verification. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Explicit unsupported-feature reporting. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Preservation of unsupported content where feasible. | Not implemented | —
Optional legacy compatibility engines. | In progress | Sandboxed Office preview tested. Legacy conversion matrix pending
Engine health and diagnostics. | In progress | —

## D. PRISM Docs (7) · `ui/create/studio.h`

Requirement | Status | Evidence and remaining work
---|---|---
Rich WYSIWYG editor. | Not implemented | —
Typography and paragraph controls. | In progress | —
Headings, lists and alignment. | In progress | ui/create · test representative multi-page projects and exports
Pagination. | In progress | ui/create · test representative multi-page projects and exports
Custom page dimensions and margins. | In progress | ui/create · test representative multi-page projects and exports
Headers, footers and page numbers. | In progress | ui/create · test representative multi-page projects and exports
Tables, charts and equations. | Not implemented | —
Image insertion and manipulation. | In progress | —
Custom backgrounds and image opacity. | In progress | —
Document templates. | In progress | —
Comments and links. | Not implemented | —
Document outline. | Not implemented | —
Reliable undo/redo. | In progress | —
Autosave and recovery. | In progress | ui/create/recovery.h · rollback and stale writes tested. Crash injection and corruption handling pending
Print and export. | In progress | —
Editable native storage. | In progress | —
Supported DOCX interoperability. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps

## E. PRISM Slides (7) · `ui/create/studio.h`

Requirement | Status | Evidence and remaining work
---|---|---
Native slide creation and editing. | In progress | —
Slide thumbnails and reordering. | In progress | —
Slide duplication. | In progress | ui/create · test representative multi-page projects and exports
Templates and master layouts. | In progress | —
Text boxes and typography. | In progress | —
Image and shape editing. | In progress | ui/create/pictures.h · PPTX position and rotation round trip. Shape import pending.
Tables, charts and equations. | Not implemented | —
Custom backgrounds. | In progress | —
Object layers and grouping. | In progress | —
Alignment and distribution. | In progress | ui/create · test representative multi-page projects and exports
Snap guides. | In progress | —
Speaker notes. | In progress | tests/native_office.py · imported, changed and independently reopened. Presenter workflow pending
Presenter mode. | In progress | ui/create · test representative multi-page projects and exports
Fullscreen presentation. | In progress | ui/create · test representative multi-page projects and exports
Slide transitions. | Not implemented | —
Object animations and timings. | Not implemented | —
PDF and image export. | In progress | —
Supported PPTX interoperability. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps

## F. PRISM Sheets (7) · `ui/create/sheet.h`

Requirement | Status | Evidence and remaining work
---|---|---
Efficient virtualized grid. | In progress | —
Multiple sheets. | In progress | Installed XLSX, two sheets. Verify sheet renaming and cross-sheet dependencies
Cell and range selection. | In progress | —
Keyboard editing. | In progress | —
Clipboard operations. | Not implemented | —
Cell formatting. | In progress | —
Common formula library. | In progress | —
Dependency tracking. | In progress | tests/genesis.c · A1:H20 dependency walk, changed inputs, cycle and divide errors. Larger grids pending
Automatic recalculation. | Verified | tests/genesis.c · A1:H20 dependency walk, changed inputs, cycle and divide errors. Larger grids pending
Formula error handling. | In progress | tests/genesis.c · A1:H20 dependency walk, changed inputs, cycle and divide errors. Larger grids pending
Cycle detection. | Verified | tests/genesis.c · A1:H20 dependency walk, changed inputs, cycle and divide errors. Larger grids pending
Sorting and filtering. | Not implemented | —
Freeze panes. | Not implemented | —
Row and column operations. | Not implemented | —
Charts. | Not implemented | —
CSV interoperability. | In progress | —
Supported XLSX interoperability. | In progress | tests/native_office.py · text and small grids pass. See README for fidelity gaps
Print and PDF export. | In progress | —

## G. Creative Studio and graphics (4) · `ui/create/pictures.h`

Requirement | Status | Evidence and remaining work
---|---|---
Native artboards. | In progress | —
Custom canvas dimensions. | In progress | —
Text, images and vector objects. | In progress | —
Layers and grouping. | In progress | —
Object locking. | Not implemented | —
Crop, rotate, resize and flip. | In progress | —
Image opacity. | In progress | —
Brightness and contrast. | Not implemented | —
Non-destructive effects. | Not implemented | —
Custom backgrounds. | In progress | —
Rulers, guides and snapping. | In progress | —
Reliable transformations. | In progress | ui/create · test representative multi-page projects and exports
Templates. | In progress | —
PNG, SVG and PDF exports where appropriate. | In progress | —

## H. PDF Studio Pro (6) · `ui/studio.h`

Requirement | Status | Evidence and remaining work
---|---|---
PDF creation. | In progress | See PROGRESS.md and tests/workflows.py. Expand representative workloads
Images to PDF. | In progress | —
Merge and split. | In progress | —
Extract and insert pages. | In progress | —
Reorder and duplicate. | In progress | —
Replace, rotate and crop. | In progress | —
Resize and compression. | In progress | See PROGRESS.md and tests/workflows.py. Expand representative workloads
Text and image overlays. | In progress | —
Watermarks and backgrounds. | In progress | —
Page numbering. | Not implemented | —
Metadata and bookmarks. | Not implemented | —
Links. | Not implemented | —
Password protection. | Not implemented | —
Forms and form filling. | Not implemented | —
Offline OCR where supported. | In progress | See PROGRESS.md and tests/workflows.py. Expand representative workloads
Print. | Not implemented | —
Visual signatures. | In progress | —
Certificate signing and validation where supported. | Not implemented | —
Verified secure redaction. | Not implemented | —

## I. Spaces 2.0 (6) · `ui/canvas.h`

Requirement | Status | Evidence and remaining work
---|---|---
Professional infinite canvas. | In progress | —
Smooth pan and anchored zoom. | In progress | —
Responsive resource cards. | In progress | —
No title/thumbnail overlap. | In progress | —
PDF and PPT previews. | In progress | —
Images, videos and folder cards. | In progress | —
Rich editable notes. | In progress | —
Specific page and slide references. | In progress | —
Direct opening of linked resources. | Not implemented | —
Drag-and-drop imports. | Not implemented | —
Multi-selection. | In progress | —
Nested grouping. | Not implemented | —
Frames and sections. | Not implemented | —
Layers and locking. | In progress | —
Resizing. | Not implemented | —
Connection handles. | Not implemented | —
Curved connectors and arrows. | Not implemented | —
Edge labels. | Not implemented | —
Drawing and annotations. | In progress | —
Minimap. | Not implemented | —
Fit-to-content. | Not implemented | —
Spatial indexing and viewport culling. | In progress | —
Hierarchical workspaces. | Not implemented | —
Portable workspace bundles. | In progress | —
Missing-resource relinking. | Not implemented | —
Backup and recovery. | Not implemented | —

## J. File management and Spotlight (5) · `ui/browser.h`

Requirement | Status | Evidence and remaining work
---|---|---
Professional file browser. | In progress | —
Grid and list views. | In progress | —
Efficient directory virtualization. | In progress | —
Quick Look. | Not implemented | —
Folder breadcrumbs. | Not implemented | —
Favorites. | Not implemented | —
Multi-selection. | In progress | —
Copy, move and rename. | Not implemented | —
Bulk operations. | Not implemented | —
Safe trash and restore. | Not implemented | —
File properties. | Not implemented | —
Drag-and-drop. | Not implemented | —
Open With integration. | Not implemented | —
Adjacent-file navigation. | In progress | —
Archive support. | Not implemented | —
Actual content indexing. | In progress | ui/index.h · text, DOCX and PDF matched. Improve coverage and navigation.
Filename/path search. | In progress | —
Current-document search. | In progress | —
Spaces and notes search. | In progress | —
Annotation search. | In progress | —
Command palette. | Not implemented | —
Search-result snippets. | In progress | —
Direct result-location navigation. | In progress | —
Incremental indexing and stale-result cleanup. | In progress | tests/index.py · 809 files, two batches and symlink replacement passed. Add failed-item cursor and stronger identity.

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
Burgundy Noir. | Not implemented | —
Smoky purple. | Not implemented | —
Espresso brown. | Not implemented | —
Graphite. | Not implemented | —
Frosted ivory. | Not implemented | —
Adjustable tint and transparency. | Not implemented | —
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
Tab transitions. | Not implemented | —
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
Supported Office viewing. | Not implemented | —
Document scanning. | Not implemented | —
PDF creation and utilities. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Notes and drawing. | In progress | Notebook.kt · installed archive and restore passed. Search, export and persistence tests pending
Spaces. | In progress | Notebook.kt · installed archive and restore passed. Search, export and persistence tests pending
Practical native authoring. | In progress | Notebook.kt · installed archive and restore passed. Search, export and persistence tests pending
Device pairing. | In progress | —
File transfers. | In progress | —
Offline functionality. | In progress | Notebook.kt · installed archive and restore passed. Search, export and persistence tests pending
Rotation and responsive layouts. | In progress | —
Accessibility. | In progress | PROGRESS.md · reader baseline only. Verify across input types and layouts
Efficient Compose state management. | In progress | —
Physical-device verification. | In progress | Notebook.kt · installed archive and restore passed. Search, export and persistence tests pending

## N. Connect and Continuity (6) · `src/connect.rs`

Requirement | Status | Evidence and remaining work
---|---|---
Authenticated QR pairing. | In progress | —
Trusted-device management. | Not implemented | docs/CONNECT_PROTOCOL.md · PR1 handles single files only
Device revocation. | Not implemented | docs/CONNECT_PROTOCOL.md · PR1 handles single files only
Local network discovery. | Not implemented | docs/CONNECT_PROTOCOL.md · PR1 handles single files only
Manual connection fallback. | In progress | —
Bidirectional transfers. | Verified | PROGRESS.md · Apex / Omni (single-file LAN, Ubuntu and Android scope)
Multi-file transfers. | Not implemented | docs/CONNECT_PROTOCOL.md · PR1 handles single files only
Folder transfers. | Not implemented | docs/CONNECT_PROTOCOL.md · PR1 handles single files only
Streaming large files. | In progress | PR1 temporary sessions only. See docs/CONNECT_PROTOCOL.md for limits
Transfer cancellation. | In progress | —
Resume after interruption. | Not implemented | —
Integrity verification. | In progress | —
Safe receive destinations. | In progress | PR1 temporary sessions only. See docs/CONNECT_PROTOCOL.md for limits
Transfer history. | Not implemented | docs/CONNECT_PROTOCOL.md · PR1 handles single files only
Duplicate handling. | In progress | —
Different-network connectivity. | Not implemented | —
Authenticated internet P2P. | Not implemented | —
NAT traversal. | Not implemented | —
Encrypted relay fallback where configured. | Not implemented | —
Network-change recovery. | Not implemented | —
Direct-to-Space sharing. | Not implemented | —
Explicit clipboard sharing. | Not implemented | docs/CONNECT_PROTOCOL.md · PR1 handles single files only
Reading-position handoff. | Not implemented | —
Annotation handoff. | Not implemented | —
Selective workspace synchronization. | Not implemented | —
Stable revisions and conflict preservation. | Not implemented | —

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
Extensible Windows integration. | Not implemented | —
Extensible macOS integration. | Not implemented | —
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
Secure credential handling. | Not implemented | —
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
