# Architecture
See [portability boundaries](PORTABILITY.md) and the [PR1 transfer contract](docs/CONNECT_PROTOCOL.md). The [Windows x64 preview](packaging/windows/README.md) uses a small Win32 host, OS PDF and image decoders and the Rust prism-core process. GTK remains the Linux desktop. The portable Rust library builds independently from the desktop feature. Continuous PDF sessions reuse a resource-limited Poppler child and retire after 45 seconds of inactivity.


One Cargo package owns argument routing, file transformations and output publication. build.rs links a GTK4 translation unit split by feature. GTK provides GSK. Media backends depend on the installed system. C avoids compiling a large binding crate on this memory-constrained host but increases lifetime review requirements. Qt is viable, switching would discard GtkSourceView and current work. No comparative toolkit benchmarks.

Prefer short-lived workers over loading Office and PDF engines into the UI. Direct Cairo drawing avoids a browser dependency. SQLite stores local state, with serialized board data designed around JSON Canvas nodes. Android uses Kotlin and platform document grants to avoid ABI packaging for Rust. Keep the transfer wire contract independent of platform renderers.

## Project Liquid Glass
Host GTK 4.22 renders semantic palette tokens and gradients via GSK. Soft Glass uses composited in-app materials. GDK queries alpha and compositing support for optional Native alpha. No portable GTK desktop blur radius is assumed. Solid mode avoids the ambient gradient. GTK stack separates Home, Files and tabbed content so browsing does not consume document width. User-triggered content indexing uses system SQLite FTS5 to avoid another search runtime.

## Genesis
Use a shared versioned JSON page model for documents, slides, artboards and sheets. Separate style tokens for exported content and application chrome. Cairo and Pango render visible pages and PDF surfaces. Project data lives under its own SQLite key. Import creates an independent editable copy. No scripting, linked content execution or executable template plugins.

Genesis implementation lives in ui/create/. Model version 1 uses JSON pages with body, notes, cells, paper, font and layers. Embedded image layers contain bounded base64 premultiplied BGRA pixels. The design-copy action creates a separate raster artboard and includes visible ink. Document and app themes are independent. See [v1 contract](schemas/project-v1.md) and tests/genesis. Migration and hostile-input coverage remain incomplete.

## Native boundary

src/main.rs routes the OS argument vector. The native adapter holds CStrings and passes argc and argv to desktop or codec through the C ABI. build.rs runs scripts/native, embeds CSS and SVG using xxd, and links one C object with the GTK, GIO, GtkSourceView, Cairo, Pango, GdkPixbuf, SQLite, json-c and libarchive shared libraries. OpenSSL and qrcodegen back Rust Connect. No webview is embedded.

ui/main.c owns GTK helpers, shared Shell and Doc state and a two-worker GSubprocess queue. Jobs call the current executable in convert mode with explicit arguments. Weak owners and serials drop obsolete completions. The Rust worker sets process limits, invokes CLI engines or codec and publishes staged results with Linux renameat2. Direct authoring exports instead use GIO exclusive creation. Single-page PDF preview paths use a bounded 12-entry cache with single distant-page eviction. The Velocity continuous reader maintains a separate viewport cache. Word boxes are requested lazily through Poppler TSV and held in memory. The original texture remains available separately from display inversion.

ui/reader.h masks secondary surfaces while preserving their visibility. ui/reading.h manages display transforms. ui/pdf_text.h maps page words to normalized ink coordinates. ui/ink.h and ui/palette.h accept legacy numeric stroke headers and new style objects followed by normalized coordinate pairs. Ink keys include file path, size, modification time and page. Local ink is separate from standard PDF annotations.

Genesis tabs keep an editable json-c tree and a saved serialization. New keys use INSERT. Existing keys use a conditional UPDATE matching the last successful serialization, leaving a divergent tab dirty on conflict. JSON history, image surfaces and SQLite bindings have separate memory costs. Settings, notes, board data, recent paths and local projects use workspace.sqlite. The FTS5 index is a separate database. Android stores local settings and consumes document grants independently.

## Velocity source checkpoint

The existing process isolation is retained. `geometry` uses Poppler metadata to build row offsets from page dimensions and rotation; `flow-render` uses a bounded requested resolution. The continuous reader schedules visible previews ahead of thumbnails, cancels stale viewport subprocesses, and decodes PNGs into cached Cairo surfaces on GTask threads. A weak document owner gates delivery. Each continuous tab has a 24-entry/64 MiB decoded cache target and no more than two outstanding page requests in its active viewport scheduler. Per-tab limits are not global memory limits. The separate worker process per uncached page remains; persistent Poppler integration is a future profiled migration, not part of this checkpoint.

The geometry helper is independent of GTK and has standalone tests. Page coordinates for ink and search remain normalized, and search results can jump in the continuous viewport. Direct freehand ink editing still uses the single-page surface. Reader keyboard navigation keeps input/editor focus and gallery boundaries separate. Android `ReaderTransform.kt` separates the centroid/offset transform from Compose layout. Its JVM test exercises only math; physical gestures remain a release gate.

Genesis text autosave is debounced by 450 ms, with the same conditional SQLite revision write, explicit save and dirty-close protections. Full JSON snapshots and synchronous work during the actual persistence operation remain; asset-store and command-history migrations are intentionally deferred pending native validation. No data format or license changes are made.

## Velocity 2 refinement (source, native build pending)
The existing C/Rust native boundary and project schema are preserved. `ui/scheduling.h` defines stable priority classes and one background slot within the existing two-worker limit. Preview work remains bounded subprocess work; no native persistent Poppler engine has been added. `ui/flow.h` distinguishes decoded resolution from requested resolution and tracks in-flight decoding, retains pending cache entries during eviction and delays rendering during pinch. `ui/motion_math.h` supplies a small pure interpolation function for the GTK frame-clock navigation overlay. `ui/canvas.h` uses a per-board bounded lazy preview cache; all Office preview conversions reuse the existing sandbox path. Existing file links remain references, not copies. History snapshots remain bounded, not yet command-based. Android normal PDF reading now uses a lazy page list and serialized preview decoding; Pure keeps its existing page-oriented ink/zoom model. These changes need native integration and real-device verification before release.

## Apex Office boundary

The Rust worker launches Bubblewrap under a 90 second coreutils foreground timeout in the existing cancellation group. The network remains unshared. Debian registry files are mounted read-only when present, alongside the existing system runtime and fonts. Each conversion uses a fresh tmpfs profile, a fixed input basename and a private output directory. Only a regular nonempty PDF with a matching header proceeds to staging or thumbnail rendering. There is no unsandboxed retry.

## Zenith native Office path

The portable Rust Office reader follows internal OPC relationships in document order from the root, workbook or presentation. ZIP input and total XML reads are bounded to 32 MiB, individual XML reads to 8 MiB and trees to 150,000 nodes. There is no external entity, network, macro or filesystem extraction step. The worker publishes a new v1 project for the GTK editor. The writer creates fresh relationships and parts with no opaque source objects. The sandbox remains the separate visual preview path. The editor still takes full snapshots.

The presentation importer resolves embedded picture IDs through slide-local relationships. PNG and JPEG decoders have a 4096-pixel side limit, a 96 MiB decoder allocation limit and a 64-megapixel cumulative admission budget. Normalized images are at most 1024 pixels per side, premultiplied BGRA for Create. Export flattens image rotation, flip and fade into PNGs and reuses identical PNG parts. This deduplication covers exported decks only. Project JSON and undo snapshots still repeat pixel data.

Desktop PDF Studio uses the conversion queue and per-output private staging. qpdf reads protection settings from a private job JSON file. The GTK job owns its input secret until completion, cancellation or launch failure. The worker publishes a new file only on success.

Pocket uses Camera2 while resumed, app-private scan sessions, bundled Latin ML Kit recognition and generated PDF text layers. PDFBox Android handles protected input, AcroForm editing and AES-256 export. Page assembly is a separate copy workflow. Signed inputs and XFA are refused for editing. A platform file grant or scoped share URI crosses the app boundary. LocalFiles publishes completed imports and performs same-filesystem moves for trash and restore.

The redaction child compares the selection preview with a fresh render, overwrites selected pixels and constructs every output page from a new bitmap. Original text, links, certificates, attachments, metadata and local ink are intentionally absent. This workflow accepts multiple regions on one page per copy. It needs independent adversarial review. Signing delegates to pdfsig using a configured certificate nickname, with no passphrase on the command line. Offline reports disable OCSP and must not be treated as revocation evidence.

OpenDocument dispatch checks the package mimetype and content.xml before probing OPC relationships. Native content copies retain editable headings, text, slide notes and supported typed sparse cells. Unsupported embedded objects and formulas fail closed. ODF export writes an uncompressed leading mimetype, manifest, content and styles through the existing staged publication path.

Workbook evaluations identify cells by sheet index and sparse coordinates for each calculation pass. Qualified references resolve by name, with ambiguity reported as a reference error. Workbook mutations rewrite references on a copy and reject invalid addresses, oversized expressions and deletion of referenced endpoints. frozenRows and frozenCols are optional v1 fields. The Office bridge normalizes GTK decimal integer ordinals without truncating fractional geometry.

Optional sheet chart data holds zero-based col and row, count, line mode and one to six adjacent numeric series. Optional plot selects pie (1), doughnut (2) or horizontal bar (3). Circular plots use one series. Recalculation and export read the source cells. Unsupported drawing collections require compatibility preview.

### Portable Spaces v1
The GTK worker and Pocket share a ZIP envelope containing UTF-8 space.json and flat assets/<id>-<filename> entries. Coordinates use desktop board units. Pocket converts each horizontal cell to 140 units and vertical cell to 110. Ink stores alternating offsets relative to its origin. Page references are one-based. File nodes reference embedded entries only. Imports create independent boards and local copies. Readers constrain metadata to 8 MiB, assets to 440 MiB expanded, nodes to 2048 and edges to 4096. Pocket embeds scans as PDF snapshots. Nested links and folders require separate handling and block export.

### Pocket library boundaries
DocumentSearch reads app-owned incoming, export, embedded Space and paired files on demand. Search opens PDF and PPTX locations directly and identifies paragraph or sheet references for Office hits. It limits Office/PDF inputs to 16 MiB and PDFs to 200 pages. MediaStore enumeration uses names. LocalFiles stages ZIP extraction in a hidden directory before a single publish. Extraction refuses hidden or ambiguous path components, more than 16 levels, 2048 entries or 440 MiB expanded. ZIP creation flattens the selected files with collision suffixes. Trash retains the source subtree under a unique recovery ID.

### Layer units and interchange

Picture layers (type 4) store rotation as quarter turns and opacity as 0–100. Their outer frameRotation uses degrees. Other layers use rotation in degrees and opacity in 0.05–1. Picture mask values 0–3 select none, ellipse, diamond and rounded corners in cropped normalized coordinates. Office picture copies bake adjustment pixels. Keep the PRISM source for reversible edits. ODP picture references resolve only inside the package through the bounded Office decoder. Presentation frame geometry uses points. ODP is a content copy with limited styling.

### Pocket OpenDocument boundaries

Pocket reads UTF-8 OpenDocument content through a namespace-aware SAX handler with depth and expansion budgets. It excludes DTDs and external entities. ODT maps to editable paragraphs, ODS to sparse cells with a limited local formula vocabulary, and ODP to a text-only Deck. Content copies omit embedded resources and detailed styling. The portable exchange check uses the desktop converter to produce fixtures and independently reopen Pocket exports. Run `bash tests/pocket_exchange.sh` after building desktop debug and compiling release Kotlin. Set ANDROID_HOME to the local SDK and KOTLIN_STDLIB to the runtime JAR.
