# Architecture

One Cargo package owns argument routing, file transformations and output publication. build.rs links a GTK4 translation unit split by feature. The installed runtime already includes GSK and GStreamer. C avoids compiling a large binding crate on this memory-constrained host but increases lifetime review requirements. Qt is viable, switching would discard GtkSourceView and current work. No comparative toolkit benchmarks.

Prefer short-lived workers over loading Office and PDF engines into the UI. Direct Cairo drawing avoids a browser dependency. SQLite stores local state, with serialized board data designed around JSON Canvas nodes. Android uses Kotlin and platform document grants to avoid ABI packaging for Rust. Keep the transfer wire contract independent of platform renderers.

## Project Liquid Glass
Host GTK 4.22 renders semantic palette tokens and gradients via GSK. Soft Glass uses composited in-app materials. GDK queries alpha and compositing support for optional Native alpha. No portable GTK desktop blur radius is assumed. Solid mode avoids the ambient gradient. GTK stack separates Home, Files and tabbed content so browsing does not consume document width. User-triggered content indexing uses system SQLite FTS5 to avoid another search runtime.

## Genesis
Use a shared versioned JSON page model for documents, slides, artboards and sheets. Separate style tokens for exported content and application chrome. Cairo and Pango render visible pages and PDF surfaces. Project data lives under its own SQLite key. Import creates an independent editable copy. No scripting, linked content execution or executable template plugins.

Genesis implementation lives in ui/create/. Model version 1 uses JSON pages with body, notes, cells, paper, font and layers. Embedded image layers contain bounded base64 premultiplied BGRA pixels. The design-copy action creates a separate raster artboard and includes visible ink. Document and app themes are independent. See [v1 contract](schemas/project-v1.md) and tests/genesis. Migration and hostile-input coverage remain incomplete.
