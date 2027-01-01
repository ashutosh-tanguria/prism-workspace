<img src="assets/prism-premium.svg" alt="PRISM" width="96" />

# PRISM

> **Apex + Omni development preview.** [Portability](PORTABILITY.md) · [Current verification and open work](PROGRESS.md) · [Measurements](BENCHMARKS.md). The gallery retains earlier Ascension screenshots.
[View verified desktop and phone workflows](docs/VERIFICATION.md)

![PRISM desktop reader](docs/screenshots/omni/reader.png)

[Watch the current Ubuntu reader demo](docs/screenshots/omni/reader.webm) · [Pure Mode](docs/screenshots/omni/pure.png) · [Pocket navigation](docs/screenshots/omni/pocket-navigation.webm)

A native local workspace for Linux with an experimental Android companion. Version 0.1.0 is for evaluation. Keep independent copies of important files.

## Start on Ubuntu amd64

The current build was tested from an extracted package on Ubuntu 26.04. With the local artifacts in release/, verify them before installation.

```sh
(cd release && sha256sum -c SHA256SUMS)
./release/prism
# Optional system installation
sudo apt install ./release/prism_0.1.0_amd64.deb
```

The package installs the prism command, desktop entry, icon, .prism MIME definition and license inventory. KDE, Wayland, clean installation and upgrades remain unverified. See [build instructions](CONTRIBUTING.md) for source builds and Pocket.

## Read and create

Open files with Ctrl+O, create with Ctrl+N and search with Ctrl+K. Use Ctrl+Shift+F for Focus or F9 / Ctrl+Shift+Z for Pure. Power User settings offer alternate Ctrl+Shift+G / Y bindings. F11 toggles fullscreen independently. F10 or the top edge reveals navigation. Escape dismisses temporary controls and restores the previous mode.

### Desktop layout shortcuts

| Key | Action |
| --- | --- |
| F2 | Toggle the status bar |
| F3 | Toggle the toolbar |
| F4 | Toggle the tab bar |
| F6 | Toggle the sidebar |
| F7 | Toggle the file browser panel (from the Files view it opens that view instead of toggling) |
| F8 | Toggle the inspector |
| F9 | Toggle Pure mode (Zen) |
| F10 | In Pure or Focus mode, reveal the navigation island |
| F11 | Toggle fullscreen |

During a presentation in a Studio tab, F9 ends the presentation (like Escape) instead of toggling Pure mode.

Continuous reading is the default in the new source. Reading options retain single and two-page views. Search result navigation supports the continuous view; direct drawing still uses single-page mode. For a PDF, use Page Up / Down, Ctrl+F to load searchable words, Enter to find and drag across words for actions. Text access requires Poppler and an embedded text layer. Ctrl+Shift+A opens the ink palette. Its settings control ink, layer and docking. Lasso delete removes strokes whose starting point lies inside the loop. Annotations are stored locally. The design-copy button transfers the displayed page and ink to a raster artboard.

Genesis saves local projects under Spaces. Export .prism for editable interchange. PDF and PNG are rendered copies. Use a new destination for each export. A conflicting save leaves the project dirty. Export a separate editable copy before closing.

## Capability matrix

|Input|Native workflow|Limits or dependency|
|---|---|---|
|PDF|Single, continuous and two-page reading, word search, local markup, marked page, page restoration, fit and zoom|Poppler and qpdf. No secure redaction, certificate signing or standard embedded ink export|
|PDF Studio|Merge, extract, reorder, insert, replace, rotate, compress, render, extract text|Select two PDFs in tab order for insert or replace. The second entire file goes before or replaces the indicated page in the first|
|DOCX, PPTX, XLSX, ODT, ODP, ODS|Optional conversion to PDF preview, selected XML text indexing|LibreOffice and isolation requirements apply. Native OOXML editing covers a subset below|
|Markdown, TXT, JSON, source|GtkSourceView editing, search, local drafts, Markdown preview and JSON formatting|First 2 MiB preview for large inputs. Invalid UTF-8 opens read-only|
|CSV|Text, records conversion, editable .prism sheet import, values CSV export|UTF-8, 1 MiB, sparse sheet import with literal text including leading equals|
|Images|Preview, ink, bounded image layers, rotation, flip and conversion|Installed codecs determine formats. Artboard copies are rasterized|
|Audio, video|GTK playback, optional audio export|Host media plugins and FFmpeg availability vary|
|Archives|List and extract to a new directory|libarchive, regular files and directories only, limits apply|
|.prism|Documents, presentations, sheets and artboards|[Version 1](schemas/project-v1.md), source and preview, partial editing|
|Spaces|File cards, notes, drawings and connectors|Local references. Moving a file may break its link|
|Connect|Foreground, single-file authenticated transfer|[PR1](docs/CONNECT_PROTOCOL.md), no discovery, resumable transfer or synchronization|
|Pocket|Compose file viewer, PDF/image Pure, notes, sharing and transfer code|Evaluation APK only, Android 9+, selected physical workflows verified|

Indexing is opt-in per selected folder, nonrecursive and local. Settings lists engine availability. Missing tools leave dependent operations unavailable. No browser runtime or desktop blur service is required.

[Progress](PROGRESS.md) · [Architecture](ARCHITECTURE.md) · [Measurements](BENCHMARKS.md) · [Limitations](KNOWN_ISSUES.md) · [Security](SECURITY.md) · [Roadmap](ROADMAP.md) · [Changes](CHANGELOG.md)

GPL-3.0-or-later. See [LICENSE](LICENSE) and [third-party notices](THIRD_PARTY_NOTICES.md).

### Experimental native Office editing

Open a DOCX, PPTX or XLSX and choose **Edit copy**. Export a fresh file from Create. The original remains intact. For headless use, run `prism convert office-import copy.prism source.docx` then `prism convert office-export edited.docx copy.prism`. The project kind determines the output format. Both commands work without LibreOffice.

| Format | Editable subset | Limits |
|---|---|---|
| DOCX | Paragraphs, headings, basic emphasis, inline pictures, simple tables, headers, footers and explicit page breaks | 64 KiB per explicit page. One inline style per run. No automatic source pagination |
| PPTX | Slide text in presentation order, speaker notes, embedded PNG and JPEG layers | Basic shape geometry and editable text. Master layouts unsupported. Images fit within 1024 pixels. Cropping, source transforms and groups are omitted |
| XLSX | Sparse typed cells through XFD1048576, emphasis, fill, decimal and percent, local formulas and shared A1 references | 200,000 populated cells per sheet within project limits. Shared formulas expand to individual expressions. Array formulas and cross-sheet evaluation unsupported |

Up to 100 slides or sheets. Complex formatting, non-slide pictures, charts, links, macros and unsupported objects do not transfer. PRISM markup can change text appearance. Keep the source for fidelity and use the sandboxed preview for visual comparison. Test with `python tests/native_office.py target/release/prism` using python-docx, python-pptx and openpyxl.
