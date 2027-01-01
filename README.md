<img src="assets/prism-premium.svg" alt="PRISM" width="88" />

# PRISM

[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)
[![Experimental release](https://img.shields.io/github/v/release/ashutosh-tanguria/prism-workspace?include_prereleases)](https://github.com/ashutosh-tanguria/prism-workspace/releases/tag/v0.1.1-experimental.2)
[![Linux x64](https://img.shields.io/badge/Linux-x86__64-32644f)](docs/INSTALL.md)
[![Native checks](https://github.com/ashutosh-tanguria/prism-workspace/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/ashutosh-tanguria/prism-workspace/actions/workflows/ci.yml)
[![Android source](https://github.com/ashutosh-tanguria/prism-workspace/actions/workflows/android.yml/badge.svg?branch=main)](https://github.com/ashutosh-tanguria/prism-workspace/actions/workflows/android.yml)

Read a PDF, pull out the pages you need and keep your notes and linked files together in a Space. PRISM runs locally with a Rust document engine and a native GTK desktop.

**[Download PRISM](https://github.com/ashutosh-tanguria/prism-workspace/releases/tag/v0.1.1-experimental.2)** · [Installation](docs/INSTALL.md) · [Good first issues](https://github.com/ashutosh-tanguria/prism-workspace/issues?q=is%3Aopen+label%3A%22good+first+issue%22) · [Contribute](CONTRIBUTING.md)

![PRISM desktop showing a PDF in the dark reader](docs/screenshots/ascension/reader-dark.png)

| Slide editing | Linked notes in a Space |
|---|---|
| ![Presentation Studio](docs/screenshots/ascension/slides.png) | ![Canvas with connected cards](docs/screenshots/ascension/canvas.png) |

[Desktop captures](docs/VERIFICATION.md) use sample files from an earlier Linux preview. Windows has a smaller interface.

## Install the experimental release

| Platform | Availability |
|---|---|
| Ubuntu 26.04 amd64 | Primary test platform, DEB |
| Fedora 43 x86_64 | Experimental RPM, container smoke test |
| Arch Linux x86_64 | Experimental package and PKGBUILD, container smoke test |
| Windows x64 | [Portable developer preview](packaging/windows/README.md) with a read-only viewer, session files and image-to-PDF export |
| Android | Local evaluation only, [distribution checklist](docs/ANDROID.md) |
| Debian and other Linux versions | Source builds only, compatibility unverified |
| macOS | Planned, community contributions welcome |

On Ubuntu, download the DEB and SHA256SUMS from the [release](https://github.com/ashutosh-tanguria/prism-workspace/releases/tag/v0.1.1-experimental.2). Check that the DEB reports OK before installing.

```sh
sha256sum --check --ignore-missing SHA256SUMS
sudo apt install ./prism_0.1.1_amd64.deb qpdf poppler-utils
```

Use trusted files and keep backups. Read the [known limitations](docs/RELEASE-0.1.1.md) before exporting or syncing documents.

Open files with **Ctrl+O**, create with **Ctrl+N** and search with **Ctrl+K**. For Office documents, start with a preview. Use **Edit copy** for simple changes. Keep the editable project and export to a fresh path. Check the result before sharing.

## Compatibility

The following workflows describe the Ubuntu desktop.

| Workflow | Release status | What to expect |
|---|---|---|
| PDF reading | Supported on Ubuntu | Scroll, zoom, navigate, find embedded text and keep local markup. Scans need OCR for text search. |
| PDF tools | Supported on Ubuntu | Create from text or images, merge, extract, reorder, rotate, crop and render pages. Use a new destination. |
| Images and text | Supported on Ubuntu | PNG and JPEG viewing, plain text and Markdown editing. Other codecs depend on the system. |
| Office preview | Conditional | Install LibreOffice and bubblewrap. PPTX preview uses a static PDF. Legacy PPT, complex layouts and missing fonts can cause differences or failure. |
| Docs, Slides and Sheets | Experimental | Edit basic DOCX paragraphs, PPTX slide content and XLSX cells in a copy. CSV works for values. Verify formulas and formatting. |
| Spaces and search | Local use | Organize notes and files on boards. Refresh selected folders after changes. Back up linked files too. |
| OCR and Connect | Experimental | Desktop OCR requires Tesseract. Use a private LAN, compare pairing codes and choose a dedicated folder. |
| Pocket | Local evaluation only | Android scanning, image PDFs, OCR and phone sync are outside this public release. |

[Build from source](CONTRIBUTING.md) · [GPL-3.0-or-later](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Long-term roadmap](ROADMAP.md)

## How the project fits together

| Path | Responsibility |
|---|---|
| `src/` | Rust document formats, conversion workers, platform contracts and transport |
| `ui/`, `assets/` | GTK 4 desktop, reader, creation tools, styles and brand assets |
| `apps/android/` | Pocket in Kotlin and Compose |
| `packaging/`, `scripts/` | Platform hosts, desktop integration, build and packaging tools |
| `schemas/`, `tests/` | File contracts, synthetic examples and regression checks |

Start with the [architecture](ARCHITECTURE.md), [roadmap](ROADMAP.md) and [changelog](CHANGELOG.md). Please follow our [community conduct guidelines](CODE_OF_CONDUCT.md) and [report security issues privately](SECURITY.md).
