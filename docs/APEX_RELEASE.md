# PRISM Apex 1 · desktop preview

This experimental build integrates continuous reading, bounded background previews, elastic navigation and the isolated Impress conversion fix. Existing 0.1.0 package metadata is retained. The prerelease tag identifies the source. Back up important work and compare checksums before installing.

Ubuntu 26.04 amd64 with GTK 4.14 or newer, GtkSourceView 5 and glibc 2.42 or newer. Install the local DEB with apt to resolve runtime dependencies. PDF workflows use Poppler utilities and qpdf. Office preview requires LibreOffice filters, coreutils and working Bubblewrap namespaces. No Office components are bundled.

Verify the downloaded assets with `sha256sum -c SHA256SUMS`. The desktop inventory covers Cargo dependencies. System libraries and attribution are described in THIRD_PARTY_NOTICES.md and the packaged licenses.

Known limits include subprocess rendering, single-page ink editing, partial authoring, one-file LAN transfer and incomplete gesture testing. Android source is included. The local evaluation APK is excluded pending Android redistribution review. See PROGRESS.md for verification details.
