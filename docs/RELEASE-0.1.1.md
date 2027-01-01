# PRISM 0.1.1 · Experimental Ubuntu release

The public download targets Ubuntu 26.04 amd64. Start with PDF reading, page extraction and merging, PNG and JPEG files, or local notes. See the [compatibility matrix](../README.md#compatibility) and [installation guide](INSTALL.md).

This build updates the ZIP and JSON libraries, rejects undecodable Office and Space entry names, cleans up private bookmark job inputs and disables unfinished PDF form filling. The desktop package contains the dependency inventory and notices. The accompanying source archive includes the locked Rust dependency sources. After installing the build prerequisites in CONTRIBUTING.md, run `cargo build --release --locked --offline` in the extracted source directory.

## Known limitations

- Keep the original and export copies to unused paths. Reopen important outputs. Local ink, drafts and history can live outside the document. Avoid concurrent edits. Recovery cannot guarantee the last change.
- Static Office previews need LibreOffice, bubblewrap and suitable fonts. Edit copies can lose macros, layout, embedded objects, animations and unsupported formulas. Check spreadsheets independently.
- OCR can miss or misread text. A searchable PDF flattens visible pages and can omit links, signatures and annotations. Pixel removal and certificate tools are experimental. Do not rely on them to hide secrets or establish authenticity.
- The workspace and search index can contain readable document content. Use trusted files and private networks. Restrict shared paths before pairing. Empty path filters can share the entire selected library.
- Phone pairing, camera scanning and mobile OCR are outside this build's public qualification. Pocket stays local pending Android dependency notices, security review and ML Kit redistribution and disclosure review. No APK is included.
- WAN connectivity, advanced creative tools, full Office fidelity and other desktop platforms remain outside release scope.
