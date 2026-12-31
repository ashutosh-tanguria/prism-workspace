# PRISM portability

| Target | Architecture | Compiled here | Runtime evidence | Official support |
|---|---|---|---|---|
| Ubuntu amd64 | GTK4 and Linux host | Yes | Selected desktop workflows | Experimental |
| Android 15 | Kotlin and Compose | Yes | Connected LAVA device | Experimental |
| Debian, Mint, Arch, Fedora | Linux adapter candidate | No | None | None |
| Windows, macOS | Portable conversion CLI candidate | No | None | None |
| iOS | Portable library candidate only | No | None | None |

The portable host builds separately with `cargo build --locked --no-default-features --features portable-cli --bin prism-core`. Run `prism-core --capabilities` for platform and operations, or `prism-core convert images-pdf output.pdf page1.png page2.jpg`. It shares native Office, JSON, CSV and image PDF dispatch with the Linux desktop. Output is staged in the destination directory. Publication requires hard-link support and fails if the destination exists. This host has been built on Linux only. It has no GUI, external converters or reader sandbox.

Run `cargo test --locked --no-default-features --lib` to exercise the Rust CSV, JSON, OOXML, sheet and PR1 validation boundary without GTK, OpenSSL or a Linux SDK. This checks separation on the host only. Pocket implements the wire format independently. See [PR1](docs/CONNECT_PROTOCOL.md).

The desktop feature selects the Linux host. Its adapter owns resource limits, secure file opening, no-replace publication, disconnect polling and sandboxed Office execution. It restricts Office discovery to trusted executables mounted inside the namespace. Missing sandbox capability fails closed. The shell obtains its executable from Rust and data and temporary directories from GLib.

PDF work runs outside GTK in Poppler GLib workers. The continuous reader exchanges local native-endian Cairo pixels. This IPC is private to a single machine. GTK uses GSK, compositing checks and solid materials. Pure geometry and motion live in toolkit-free headers. Native Compose gestures and springs still have separate implementations.

Remaining boundaries include POSIX C file access, GTK process groups, clipboard and launch integration, SQLite indexing, external converter discovery, shared design tokens, platform credential stores and graphics backends. Existing absolute file links are local references, unsuitable for portable bundles. Future hosts need equivalent sandboxing, private storage, atomic no-replace and disconnect handling before enabling those features.

Compile with `cargo build --locked --release`. Package an existing matching binary with `bash scripts/package-deb target/release/prism` or use `bash scripts/package` for both. DEB dependencies and SDK names target the current Ubuntu ABI. Other installers and cross-target builds remain unverified.

The portable CLI accepts `prism-core import FILE` and `prism-core projects`. Imports create editable copies under Projects in the user data directory. Windows uses LOCALAPPDATA/PRISM/Data, macOS uses ~/Library/Application Support/io.prism.workspace and Linux uses the prism directory under XDG_DATA_HOME. Existing filenames are preserved. Only Linux has compilation evidence.
