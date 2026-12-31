# PRISM daily driver · 31 December 2026

## Current evaluation

The 59 items below follow the brief’s six feature sections in order. Each bullet has equal weight. **V** means implemented with representative evidence. **I** means implemented but missing representative verification. **P** means partial and earns no implementation credit. Verification counts V only. Delivery is tracked separately. This is a daily-use evaluation, independent of the larger Zenith ledger.

| Area | V | I | P |
|---|---:|---:|---:|
| PDF | 6 | 3 | 0 |
| Lectures | 3 | 2 | 1 |
| Wireless | 3 | 10 | 1 |
| Interface | 6 | 6 | 0 |
| Pocket | 4 | 4 | 0 |
| Spaces and files | 6 | 4 | 0 |
| Total | 28 | 29 | 2 |

**Implementation 57/59 (96.6%) · verification 28/59 (47.5%).** The counts include retained baseline evidence identified below. No score represents a general performance, fidelity or security guarantee.

### PDF

1. I — Continuous scrolling uses bounded previews followed by device-scale refinement. Sustained HiDPI smoothness needs hardware evidence.
2. I — Corrected cursor anchoring on vertically centered slides. Physical pinch and touchpad latency remain unmeasured.
3. I — Bounded worker, raster cache and adaptive 32-to-1 page text windows. Sustained memory pressure needs measurement.
4. V — The right-edge scrollbar and document viewport were inspected at page 520.
5. V — LateKeyword matched on page 520. Bookmark toggle and prior page-local selection/copy checks passed. A single oversized page can still report incomplete search. Scans require OCR.
6. V — Baseline page-specific continuous ink and undo, plus page-specific marked PDF output.
7. V — Floating controls and Pure Mode retained from baseline reader checks.
8. V — Selective crop and new all-page ink export passed. Original text remained unchanged. Prior qpdf split, order, merge, rotation and recompression checks stand. Pages → Export PDF with ink flattens visible layers and does not preserve interactive forms, signatures or links. Crop is visual, never redaction.
9. V — GTK keyboard search, Ctrl+D, F5, Left and Escape exercised.

### Lectures

1. P — Native linear equations, group geometry, tables, images, common autoshapes, connectors and arrowheads now render on desktop and Pocket. Exact typography, complex layouts and legacy desktop PPT remain approximate. Ubuntu still defaults to sandboxed Office. Both paths emitted two-page PDFs from the lecture fixture. Legacy PPT needs representative qualification.
2. V — Shared continuous reader and Pocket slide paging exercised.
3. I — Zoom and navigation share reader geometry. Physical smoothness remains unmeasured.
4. V — Centered presentation, stepping and Escape verified in the shared reader.
5. I — Pocket slide ink undo/redo exercised. Reopen and two-device PPTX ink persistence still need qualification.
6. V — Academic table edit, independent reopen, preview and PDF export passed. Use Edit copy to preserve source material.

### Wireless

1. I — UDP candidate discovery with a certificate pin. Local reply checked, LAN rediscovery pending.
2. V — Pinned TLS, first-use device credential and rejection of another client checked. Keep the invitation private. Camera scanning remains unqualified.
3. I — Managed library mirrors files in both directions. A selected Android provider tree is mirrored under Phone. Desktop edits and desktop-created files are written back to the provider only when its bytes still match the imported baseline. Writes verify the provider hash and restore a temporary backup on failure; conflicts preserve a Pocket-hash copy and trigger re-import. Provider deletions do not propagate. Device qualification pending.
4. V — Interrupted PS3 upload continued from actual saved bytes. Offset download matched. Baseline PR2 still resumed matching data and restarted mismatches.
5. I — Scheduled Android sync, explicit phone folder selection, conflict-preserving write-back to the selected provider tree and optional paired-only desktop login service. One library per profile. Device qualification remains open.
6. V — The phone received the fixture, restored page 2 of 3, displayed Ubuntu ink and returned a second stroke over an ADB forward.
7. I — Freehand layers merge by normalized geometry per page. Previous common strokes propagate erasures. Concurrent additions survive. Desktop rectangles, ellipses, arrows, underlines, strikethroughs, comments and sticky notes arrive as bounded read-only normalized objects and render in the paired library. Rich objects stay editable only on desktop; device qualification pending.
8. I — Handoff over the paired library is implemented. Physical wireless handoff remains unverified.
9. I — Divergent contents retain a Pocket-hash sibling and desktop history. New conflict paths need physical qualification.
10. I — Persistent hashes, source stamps and page baselines detect offline changes at reconciliation.
11. I — Android registered persisted periodic job 39471 with a network constraint. Periodic reconnect and resumed files need an extended disconnect / reconnect run under Android power management.
12. P — Invitations prefer a private Tailscale/WireGuard overlay address when present, and the configured relay field accepts several TCP forward candidates tried after direct and LAN discovery. No external relay or overlay was provisioned and no NAT traversal was demonstrated. Paid infrastructure was not provisioned.
13. I — Direct TLS sockets work on loopback. A physical direct route remains unverified.
14. I — Configurable TCP forwarding retains end-to-end TLS. The phone selected the fallback and exchanged the file and ink through an ADB reverse forward. No external relay has been provisioned. See [deployment and limits](docs/CONNECT_PROTOCOL.md).

### Interface

1. V — Glass materials inspected in the desktop reader and board.
2. I — Custom themes implemented. All theme and scaling combinations remain unqualified.
3. V — Compact tabs and navigation inspected.
4. V — Reader area inspected before, during and after presentation.
5. V — Existing panel visibility and presentation restoration exercised.
6. V — Desktop fullscreen and immersive phone controls exercised.
7. V — Floating board controls and mobile annotation controls exercised.
8. I — Elastic navigation remains unqualified under rapid switching.
9. I — Independent leading and trailing springs implemented on both platforms.
10. I — Interruptible transitions require compositor timing checks.
11. I — Menus, dialogs, collection popover and toolbars styled. Complete keyboard and sizing coverage pending.
12. I — Typography and spacing inspected on representative screens. Broad scale coverage remains open.

### Pocket

1. I — Physical PDF and PPTX reading exercised. Binary PPT opens in a bounded, read-only text compatibility view that never runs macros or embedded objects. Original layouts, media and animations are not shown. The view compiles into the APK; device check is pending because the phone became unauthorized.
2. I — Single-finger swipes passed. Real simultaneous touch input and rotation remain unqualified.
3. V — Drew, undid and redid on both formats. Eraser now selects the nearest segment. Precise physical targeting needs checks.
4. V — Open Document and synthetic media grants exercised. Provider-specific long-term access remains unqualified.
5. V — Entered and exited Pure Mode on both formats.
6. V — Reader, file and Connect navigation exercised. The corrected dark-theme title was inspected on the paired PDF.
7. I — Wireless client and scheduled sync implemented. Untethered physical testing remains open.
8. I — Local rendering and cached library access work independently of a desktop. Extended offline operation still needs testing.

### Spaces and files

1. V — Rendered PDF, lecture and note cards inspected together.
2. V — Titles and thumbnail boundaries inspected in the course fixture.
3. I — Expanded card control implemented. More varied aspect ratios need inspection.
4. V — Open badge navigated from a card to the saved PDF position.
5. V — Nested Course, Papers and Slides collection counts and group focus inspected. Shift-drag moves descendants.
6. V — Directional connectors inspected on horizontal and vertical routes.
7. I — Touchpad pan and pointer zoom implemented. Physical smoothness unmeasured.
8. I — Browser and Quick Look retained. Full format and focus coverage pending.
9. V — Recursive local FTS checked on nested notes and PDF, including removal on refresh. Filename matching retained from baseline. The UI scans visible descendants, skips symlinks and limits sources to 64 MiB. PDF extraction reads up to 4 MiB with an eight-second timeout. The CLI single-folder mode retains 400-change batches.
10. I — Adjacent-file controls retained. Edge-of-folder behavior needs another device check.

### Delivery

- Stop handoff — branch `daily-driver/wireless-provider-sync`, WIP checkpoint `0aec38a`, `main` fast-forwarded to `02388a7`. WIP adds advanced slide shapes/connectors/arrowheads/equations, layout backgrounds, a bounded desktop legacy `.ppt` text importer, STUN-mapped candidates and a self-hosted opaque relay (`scripts/prism-relay`). Only `cargo check --lib` passed. GTK compilation, Android compilation, relay loopback smoke (timed out), STUN parsing, legacy PPT import and both-platform rendering are unverified. No new DEB/APK was built. Scores stay 57/59 implemented (96.6%) and 28/59 verified (47.5%). Exact continuation steps are at the top of PROGRESS.md. The older delivery notes below describe the last fully built artifacts.

- Optimized Ubuntu package and minified Pocket release APK are in Downloads. PRISM-daily-driver.sha256 verifies both. The package binaries match the active user-local installation. Desktop and app launchers point to the local install. The older system package was left intact.
- Pocket signer matched before in-place replacement. Installed bytes matched the signed file. Cold launch took 1327 ms. The test pairing and reverse forward were removed. Background login serving is opt-in and was not enabled in the user profile.
- Evidence includes tests/wireless.py, tests/reader_library.py, tests/daily_pdf.py, tests/academic_slides.py and the local .dev/final logs and captures. The desktop wrapper flagged an Xvfb DRI3 warning because it contained the word “error”. GTK logs contained only the two software-rendering warnings. No hardware acceleration claim.
- This session found the Android SDK at the prior runtime path, compiled the Kotlin code, built and signed a release APK, installed it over the matching certificate and observed a 1024 ms cold launch. Before the legacy PPT device check, ADB reported the phone as unauthorized, so no new on-device checks ran. The final signed APK in `release/` is newer than the installed build and is not yet installed.
- The remaining acceptance work is in I and P above. Advanced authoring, other ports, Creative Studio and Nexus remain deferred. No stable release was published.
