# PRISM daily-driver checklist · 31 December 2026

Local evaluation builds from dc8c819. Checked rows describe observed behavior. Open rows include partial implementations. The broader acceptance ledger remains in COMPLETION.md.

## PDF
- [x] GTK search found and highlighted the final keyword on page 520 after more than 100,000 words. Search advances through 32-page windows in either direction. A failed window reports incomplete search. The generated fixture and selective crop checks are in tests/daily_pdf.py.
- [x] Ctrl+D added and removed a page in the versioned bookmark collection. The menu lists saved pages. Prior continuous reading, selection, copy, page-specific annotation persistence and undo checks remain recorded in PROGRESS.md.
- [x] Tested split/reorder, five-page merge, rotation of page two by 90°, selective visual crop and lossless recompression. qpdf validated the outputs. Crop hides content and does not redact it. In PDF Studio choose Crop and enter all:5,5,5,5 for top, right, bottom and left percentages.
- [ ] Physical pinch latency, HiDPI sharpness, sustained scrolling and unusual page geometry still need hardware qualification. A single text batch over 16 MiB or 100,000 words can fail. Image-only pages require OCR. Selection remains page-local. Ink is workspace state and is not automatically embedded in conversion exports.

## Lectures
- [x] Sandboxed Office and independent native preview both emitted two-page PDFs from the lecture deck. tests/academic_slides.py passed table edits and PPTX reopen. F5 showed a centered page, Left stepped back and Escape restored the GTK workspace.
- [x] Pages provides thumbnail groups and whole-preview PDF export for Office. Edit copy preserves the original. Continuous and single-page modes share reading tools.
- [ ] Native slide rendering is approximate for equations, SmartArt, grouped diagrams, font substitution, master layouts and complex tables. Keep the sandboxed fallback. Binary PPT requires the desktop compatibility engine. Pocket needs a PPTX or PDF copy. Representative legacy decks and all export paths remain unqualified.

## Interface
- [x] Compact glass shell, independent tab and navigation springs, collapsible sidebar, themed menus, floating reader controls and Pure Mode are included. On the phone both readers entered and left immersive viewing.
- [ ] Every theme, scale and compact screen combination has not been visually checked. Xvfb uses software rendering and cannot qualify compositor shadows, blur or physical touchpad smoothness.

## Pocket
- [x] Verified the installed signing certificate before replacement. Used adb install -r without uninstall or data clearing. Pulled the installed APK and compared it byte for byte. Cold launch took 1321 ms on the test phone.
- [x] Opened synthetic PDF and PPTX on the phone, swiped from page 1 to 2, toggled erase, drew, undid, redid, undid again and returned to continuous reading. Continuous pages use a 24 MiB bitmap cache. Open Document grants support a recent document shortcut.
- [ ] Real two-finger input, accurate stroke eraser targeting, large lecture decks, orientation changes and provider-specific grant persistence need further checks. Ink editing is in Pure mode.

## Connect and continuity
- [x] PR1 loopback passed both 32 MiB directions, wrong pin, replay and disconnect checks. PR2 resumed a matching prefix at byte 65536 and restarted a mismatched prefix at zero. tests/connect_resume.py checks both outputs.
- [x] PR2 over an ADB reverse tunnel restored the matching test PDF on Pocket. The phone sent a 32-point stroke back to Ubuntu. Continue displayed it and stored the page layer in an isolated SQLite profile. tests/handoff.c checks geometry conversion and rejection of out-of-bounds points.
- [x] PRISM Sync in the Ubuntu app menu copies selected files or folders to and from Android Downloads/PRISM Sync over an authorized ADB connection. A physical test transferred both ways, preserved divergent copies and converged to zero transfers. The utility never propagates deletion. Folders with the same basename share a destination.
- [x] Desktop ZIP creation passed integrity checks for nested files and skipped hidden entries. See docs/CONNECT_PROTOCOL.md for limits and instructions.
- [ ] Both devices need the same original file for Continue. Handoffs are explicit and carry one page and freehand ink. Local ink wins conflicts and the alternate packet stays in Incoming. Full annotation merging, automatic background sync, permanent device trust and revocation remain open.
- [ ] LAN hints, camera QR, phone-originated folders, clipboard text and interrupted mobile transfers need independent physical checks. A fresh invitation is required to resume an original file. Generated ZIP names change between runs.
- [ ] Private VPN addresses are supported. Tailscale was signed out on Ubuntu and absent from the phone. Cross-network operation, NAT traversal and relay selection depend on a configured external transport and were not demonstrated. No built-in relay configurator or mandatory Nexus-ARK dependency.

## Spaces and files
- [x] Compact thumbnails fit the remaining card height. File titles and previews have separate drawing regions. Board tests passed fit, stroke bounds, map navigation and resize. Existing linked page opening, notes, connectors, file browser, Quick Look and adjacent file navigation remain enabled.
- [ ] Assign collection paths such as Course/Week 1 in card options. Shift-drag moves the group and its descendants. This is path-based grouping, without a separate hierarchical browser. End-to-end card interaction and full spacing coverage remain open.
- [ ] Folder content search is explicit, one level deep, up to 400 new files per pass and 64 MiB per source. PDF extraction now reads beyond page 80, with a 4 MiB text budget and eight-second timeout. Unchanged previously indexed files retain their old index. Use in-reader search for complete text traversal.

## Delivery
- [x] Downloads contains prism_0.1.0-daily-driver_amd64.deb, PRISM-Pocket-daily-driver.apk and PRISM-daily-driver.sha256. The active user-local executable matches the DEB. The desktop shortcut and application entries point to the updated local binaries. The older root-owned system package remains installed because privilege escalation is disabled.
- [x] No Excel, advanced authoring, Creative Studio, other ports or unrelated roadmap work resumed.

## Continuation from 36eb287

New implementation pending consolidated checks. See PROGRESS.md for the change list. The checked baseline above applies to dc8c819. The current wireless workflow and provisioning instructions are in docs/CONNECT_PROTOCOL.md.
