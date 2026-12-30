# PRISM — Engineering Progress

## Current Status
- Current phase: local toolchain and isolated file engines
- Current version: 0.1.0
- Last verified commit: none
- Last updated: 2026-12-30
- Overall readiness: development
## Architecture Decisions
- Decision: Rust executable, GTK4 C frontend, constrained child processes.
- Reason: limited build memory, installed native ABI, crash isolation.
- Relevant implementation paths: src/, ui/, scripts/
## Completed
- [x] Ubuntu runtime inventory and bubblewrap namespace probe
## In Progress
- [ ] Build, engine registry and native shell
## Remaining
- [ ] Workspaces, Spaces, editing, studios, settings, packaging and QA
## Blockers
- Resolved locally with extracted Ubuntu headers and authenticated Xvfb under .dev.
## Known Issues
- LibreOffice and ffmpeg absent.
## Verification
- Tests executed: environment probes
- Results: GTK4, GtkSourceView 5, qpdf and Poppler present
- Build status: pending
- UI verification: pending
- Performance measurements: pending
## Current Working Context
- Active files: PROGRESS.md
- Relevant modules: src/, ui/
- Important commands: cargo build
- Uncommitted changes: initial files
## Next Actions
1. Validate local SDK
2. Build workflows
3. Test on isolated display
## Session Handoff
- Exact continuation point: implement worker commands
- What must not be repeated: environment discovery
- Important constraints: local only, no package installation or push

## Platform status
- Desktop Core — native modules compile individually, integration pending
- Desktop Canvas — JSON Canvas subset chosen after Rnote review
- PDF and Conversion Studio — CLI worker under test. qpdf silently emits zero bytes to dot paths on this host, changed temp prefix and reject empty PDFs
- PRISM Connect — LocalSend review started, disabled by default
- PRISM Pocket — API 35 SDK and Gradle cache available, adb lists no devices
- Cross-device synchronization — pending
- Packaging and release readiness — pending

### Integration checkpoint
- Release executable built. Verified CLI images → two-page PDF, CSV → JSON, safe nested extraction, traversal rejection, merge → five pages. Ubuntu qpdf requires a PDF suffix for redirected output here. Guard retained.
- Authenticated Xvfb rendered Studio. First inspection found clipped tab titles and expanding sidebar, changes awaiting second inspection.
- Source samples documented in COMPETITIVE_ANALYSIS.md. No rival performance assumptions.
- Next: Connect TLS and Pocket, integrated UI and package tests.
- Connect: Rust TLS host/join loopback tested 32 MiB both directions, pin mismatch, replay refusal, approval gate. GTK wiring and Kotlin client need interoperability tests. Migrated ephemeral key to P-256 for Android compatibility.
- Pocket: API 35 Compose build in progress. No physical device attached.
- UI: second inspection confirmed tab widths. Found GdkPixbuf replacing output inode, corrected validation to read final path, PNG conversion retested.
- Pocket: debug APK assembled from full Compose sources. Direct client exercised against Rust on JDK 21 loopback, not on Android hardware.
- Desktop: async monitored GtkDirectoryList + virtualized GtkListView replaced initial capped listing. Xvfb confirmed light/dark, PDF and image preview, palette theme change, shelf → board, sticky note, saved Markdown edit. Panel keys exercised.
- PDF/ink checkpoint: Xvfb verified page thumbnails, arrow reorder, export, page-bound pen restoration. CLI workflow suite passed. Local release APK shrunk to 2,111,999 bytes, evaluation signature verified.
- Latest direction: Project Liquid Glass supersedes earlier interface. Preserve core and test with .dev/prism-before. Rebuild title, sidebar, home, viewer controls, search and materials, then Pocket and package.
- Liquid Glass first render inspected. New theme tokens, title bar, Home previews, three sidebar modes, Files workspace, light toggle. Fixed oversized controls observed at 800×600. Next Spotlight, contextual interactions, canvas and mobile polish.
- Spotlight now supports six scopes with SQLite FTS5. Synthetic Plan.md body search found “diagrams” when absent from filename. Baseline logged in .dev/bench-baseline. Pocket Liquid Glass build running (.dev/pocket2).
- Canvas floating tool palette, pen, marker, eraser, zoom and dynamic connectors integrated. Verified click-to-connect then drag. Appearance and mobile palettes implemented. APK re-signed after R8. Connect popover verification pending.
- Reworked Connect into a device popover, inspected actual UI. WebM playback, light mode, editor preview and Zen inspected. Peek returned to tabs, fixed to restore browser. Replaced file/archival publication with private adjacent staging and no-replace rename. Native workflows passed. Latest changes require final package checks.
- Genesis phase A. Pre-authoring commit f105a5e built and passed converter and direct transfer tests. No Git signing key or signing policy configured. Continue unsigned. Discard invalid xdotool OR-filter timing samples. Remeasure with --all and per-process window matching.
- Phase A authoring model in ui/create/model.h. Explicit pages, separate layers, bounded schema checks and editable starter copy. Studio wiring and verification next.
- Genesis native studios integrated. Created a report, edited heading, positioned a visual mark, confirmed PDF extraction. Sheet and deck UI validation next. Existing signing remains disabled. No certificate claims.
