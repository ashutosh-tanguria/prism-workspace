# Architecture

One Cargo package owns argument routing, file transformations and output publication. build.rs links a GTK4 translation unit split by feature. The installed runtime already includes GSK and GStreamer. C avoids compiling a large binding crate on this memory-constrained host but increases lifetime review requirements. Qt is viable, switching would discard GtkSourceView and current work. No comparative toolkit benchmarks.

Prefer short-lived workers over loading Office and PDF engines into the UI. Direct Cairo drawing avoids a browser dependency. SQLite stores local state, with serialized board data designed around JSON Canvas nodes. Android uses Kotlin and platform document grants to avoid ABI packaging for Rust. Keep the transfer wire contract independent of platform renderers.

## Project Liquid Glass
Host GTK 4.22 renders semantic palette tokens and gradients via GSK. Soft Glass uses composited in-app materials. GDK queries alpha and compositing support for optional Native alpha. No portable GTK desktop blur radius is assumed. Solid mode avoids the ambient gradient. GTK stack separates Home, Files and tabbed content so browsing does not consume document width. User-triggered content indexing uses system SQLite FTS5 to avoid another search runtime.
