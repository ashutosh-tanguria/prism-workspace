<img src="assets/prism-premium.svg" alt="PRISM" width="80" />

# PRISM 0.1.1 · Experimental

PRISM is a local workspace for Ubuntu. Read a lecture PDF, collect notes in a Space, preview a slide deck or extract selected pages into a new file. Use trusted files and keep backups.

[Install or update](docs/INSTALL.md) · [Release notes and limitations](docs/RELEASE-0.1.1.md) · [Security](SECURITY.md)

![PRISM desktop reader](docs/screenshots/omni/reader.png)

Open files with **Ctrl+O**, create with **Ctrl+N** and search with **Ctrl+K**. For Office documents, start with a preview. Use **Edit copy** for simple changes. Keep the editable project and export to a fresh path. Check the result before sharing.

## Compatibility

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
