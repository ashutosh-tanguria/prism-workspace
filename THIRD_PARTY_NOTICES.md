# Third-party components

PRISM source is GPL-3.0-or-later. See LICENSE and Cargo.lock. Linux packaging collects license files for the locked target dependency graph under /usr/share/doc/prism/licenses (Arch uses /usr/share/licenses/prism-workspace-bin/licenses) and writes versions, declared licenses and repository URLs to cargo-sbom.txt. This includes build dependencies. Project Nayuki's QR Code generator carries its MIT notice in the Rust source header.

The desktop executable links system GTK4, GtkSourceView 5, GLib/GIO, GdkPixbuf, Pango, Cairo, Poppler GLib (GPL-2.0-or-later), libarchive, json-c, SQLite, OpenSSL, libc and libgcc. See each installed package's /usr/share/doc directory for its terms. System media backends and optional qpdf, Poppler, LibreOffice, bubblewrap, Tesseract and FFmpeg tools are separate installations. No browser engine is shipped.

Pocket uses the Kotlin standard library, kotlinx.coroutines, AndroidX Activity, Compose, Material 3 and ZXing Core 3.5.3. Gradle declarations are in apps/android/build.gradle and scripts/android verifies the ZXing JAR digest. The evaluation APK is for local testing. Complete the Android transitive notice and source distribution review before public distribution.

Pocket development dependencies include PDFBox Android 2.0.27.0 (Apache-2.0, with Bouncy Castle dependencies) and bundled Google ML Kit text recognition 16.0.1 (Google terms). Distribution still requires transitive notices, dependency security review and review of model licensing and data disclosures.

The Windows preview uses the operating system PDF, imaging and window APIs. The ZIP includes the GPL license, Rust dependency inventory and upstream license files alongside the executables. The native host and Rust worker use the static MSVC runtime.
