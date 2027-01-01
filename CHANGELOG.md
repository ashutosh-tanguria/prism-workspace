# Changelog

## 0.1.1-experimental.2 · Distribution update

- Reuse the 0.1.1 Linux binary and add Fedora and Arch packaging.
- Add an x64 Windows reader preview and fix staged output flushing on Windows.
- Publish onboarding, compatibility checks and a private security reporting channel.

## 0.1.1-experimental

Updated ZIP and JSON dependencies, rejected undecodable entry names and disabled unfinished form writes. See [release notes](docs/RELEASE-0.1.1.md).

## Earlier engineering checkpoints

### Snapshot • Zenith

- Import editable DOCX headings and emphasis, slide text, pictures and notes, and small XLSX workbooks. Export new OOXML packages with a limited feature set.
- Recalculate chained formulas and open the previous saved project as a copy.
- Search, archive, restore and export local Pocket notes.


### Snapshot • Omni

- Reuse an isolated Poppler renderer for continuous reading. Added a right rail, fixed page-gap zoom drift and restored partial-page positions.
- Separate Rust format conversion and transfer rules from Linux host policy and DEB packaging.
- Pocket adds page zoom and elastic navigation. Android packages remain local pending redistribution review.


## 0.1.0-apex.1 • experimental desktop preview

- Integrated the Velocity reader, scheduler, Spaces previews and Pocket continuous mode.
- Fixed isolated Impress startup on Debian-style registry layouts. Added concurrent preview regression coverage.
- Replaced the packaged executable atomically to support builds while a viewer is open.
### Snapshot • 0.1.0 experimental

- Pure and Focus, floating ink, PDF word search and selection, display inversion and reading preferences.
- Genesis validation, conflict detection, layer ordering, rotation bounds, document headers and margins, CSV import and extra formulas.
- PDF insertion and replacement, additional Spotlight scopes, stale index cleanup and canvas stroke culling.
- Explicit Connect receive path, stop action and Pocket Pure for PDF and image previews.
- Ubuntu package, project MIME registration, dependency inventory and regression harnesses.

### Snapshot — Velocity source checkpoint
- Default continuous PDF/Office preview reading, variable page geometry and viewport scheduling; bounded decoded surfaces and background pixel conversion.
- Reader arrows, zoom-out and gesture wiring; Android centroid-aware transform math and double-tap wiring.
- Office engine diagnostics and retry, Spaces file picker/open badge, text autosave debounce and pinned public Android dependency.
- Added independent reader math tests and pending native integration assertions. This is a source-only checkpoint, not a released or fully runtime-verified build.

### Snapshot — Velocity 2 / Refinement (source checkpoint)
- Reserve capacity for interactive jobs; improve preview request lifecycle and page-group navigation.
- Add elastic native navigation indicator and lazy Spaces image, PDF and optional Office previews.
- Bound undo/redo history and cache board drawing preferences.
- Add Android continuous PDF preview and improve cancellation-safe page loading.
- Add clean Android CI and separate fresh desktop artifact checksums from older APKs.
- Independent C and Kotlin math checks passed. Native build, hardware interaction tests and packaging are pending.
