# PRISM daily driver · 31 December 2026

## Current evaluation

The 59 items below follow the brief’s six feature sections in order. Each bullet has equal weight. **V** means implemented with representative evidence. **I** means implemented but missing representative verification. **P** means partial and earns no implementation credit. Verification counts V only. Delivery is tracked separately. This is a daily-use evaluation, independent of the larger Zenith ledger.

| Area | V | I | P |
|---|---:|---:|---:|
| PDF | 6 | 3 | 0 |
| Lectures | 3 | 3 | 0 |
| Wireless | 3 | 11 | 0 |
| Interface | 6 | 6 | 0 |
| Pocket | 4 | 4 | 0 |
| Spaces and files | 6 | 4 | 0 |
| Total | 28 | 31 | 0 |

**Implementation 59/59 (100.0%) · verification 28/59 (47.5%).** Implementation credit means the behavior and representative code paths exist, including local tests. Verification counts only V items. The counts include retained baseline evidence identified below. No score represents a general performance, fidelity or security guarantee. Cross-network, physical-device and full-fidelity checks in I items remain open.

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

1. I — Native shapes now include `rtTriangle`, `can`, `document` and flowchart aliases; labelled autoshapes; straight, elbow and curved connectors with separate start and end arrowheads; italic frames; layout/master background inheritance; and linear OMML notation for nary, delimiters, functions, accents, bars, limits, equation arrays and matrices. A generated fixture imported expected layers, `#123456` layout background and equation text, and desktop preview emitted a valid PDF; existing slide and academic fixtures passed. Desktop now imports legacy `.ppt` as a bounded text copy with clean title/bullet extraction. Pocket uses the same text-atom set and compiles, but the new slide rendering and legacy PPT view have not been inspected on the phone. Exact typography and complex layout fidelity remain approximate; Ubuntu still defaults to sandboxed Office.
2. V — Shared continuous reader and Pocket slide paging exercised.
3. I — Zoom and navigation share reader geometry. Physical smoothness remains unmeasured.
4. V — Centered presentation, stepping and Escape verified in the shared reader.
5. I — Pocket slide ink undo/redo exercised. Reopen and two-device PPTX ink persistence still need qualification.
6. V — Academic table edit, independent reopen, preview and PDF export passed. Use Edit copy to preserve source material.

### Wireless

1. I — UDP candidate discovery with a certificate pin. Local reply checked, LAN rediscovery pending.
2. V — Pinned TLS, first-use device credential and rejection of another client checked. Keep the invitation private. Camera scanning remains unqualified.
3. I — Managed library mirrors files in both directions. A selected Android provider tree is mirrored under Phone. Desktop edits and desktop-created files are written back to the provider only when its bytes still match the imported baseline. A durable pending backup now allows the next reconciliation to finish or roll back an interrupted write, or preserve original bytes as a Pocket-hash sibling. Conflicts preserve a Pocket-hash copy and trigger re-import. Provider deletions do not propagate. Device qualification pending.
4. V — Interrupted PS3 upload continued from actual saved bytes. Offset download matched. Baseline PR2 still resumed matching data and restarted mismatches.
5. I — Scheduled Android sync, explicit phone folder selection, conflict-preserving write-back to the selected provider tree and optional paired-only desktop login service. One library per profile. Device qualification remains open.
6. V — The phone received the fixture, restored page 2 of 3, displayed Ubuntu ink and returned a second stroke over an ADB forward.
7. I — Freehand layers merge by normalized geometry per page. Previous common strokes propagate erasures. Concurrent additions survive. Desktop rectangles, ellipses, arrows, underlines, strikethroughs, comments and sticky notes arrive as bounded read-only normalized objects and render in the paired library. Rich objects stay editable only on desktop; device qualification pending.
8. I — Handoff over the paired library is implemented. Physical wireless handoff remains unverified.
9. I — Divergent contents retain a Pocket-hash sibling and desktop history. New conflict paths need physical qualification.
10. I — Persistent hashes, source stamps and page baselines detect offline changes at reconciliation.
11. I — Android registers persisted periodic job 39471 with a network constraint and now resubscribes a default-network callback while paired for a debounced resync when a network becomes available. Desktop relay control reconnect uses exponential backoff. Extended disconnect/reconnect runs under Android power management and a physical network switch remain unverified.
12. I — STUN binding discovery (RFC 5389 XOR-MAPPED-ADDRESS/MAPPED-ADDRESS) with 15-second keepalive, a self-hosted opaque relay (`scripts/prism-relay`), automatic relay reconnect and invitation candidates are implemented. Local STUN responder parsing and desktop TLS sync through the relay candidate passed. Private overlays and TCP forwards remain candidates. No public STUN/NAT router or WAN relay was provisioned or exercised, so cross-network reachability is unverified; paid infrastructure was not provisioned.
13. I — Direct TLS sockets work on loopback. A physical direct route remains unverified.
14. I — Configurable TCP forwarding, STUN-mapped candidates and a self-hosted opaque relay retain end-to-end TLS. Local relay smoke and desktop TLS relay sync passed. The physical phone has not yet used the relay over a WAN; the earlier ADB reverse forward check remains. See [deployment and limits](docs/CONNECT_PROTOCOL.md).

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

1. I — Physical PDF and PPTX reading exercised. Binary PPT opens in a bounded, read-only text compatibility view that never runs macros or embedded objects. Original layouts, media and animations are not shown. The view compiles into the APK; the phone is authorized and updated, but the legacy view has not yet been opened on the device.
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

- Current delivery — optimized `~/Downloads/prism_0.1.0-daily-driver_amd64.deb` (SHA-256 `8c582e9367d5f0a3767846e7d172e4366472ddc8b7bddf596262d68642cc8572`) and signed `~/Downloads/PRISM-Pocket-daily-driver.apk` (SHA-256 `72ea6649629eb5a68ec6460fd862bdeec862c1c584e7e2d7f184f7db9390202c`) are accompanied by `~/Downloads/PRISM-daily-driver.sha256`. The DEB binary matches `release/prism` and the active `~/.local/bin/prism`; desktop entries and `prism-relay` are installed. Android release compilation passed with the recovered SDK; the APK signed with the existing `CN=PRISM Local Evaluation` certificate (SHA-256 `6cd0bffdc9cf65e6f9fec1c59f18920f4c001c08b812c4eb29499eb9ebee77de`), installed in place without clearing data, installed bytes matched, cold launch was 808 ms, and no fatal AndroidRuntime error appeared. Focused checks passed `tests/slides.py`, `tests/academic_slides.py`, `tests/wireless.py`, legacy `.ppt` text import/preview, the rich slide shape/connector/equation/layout fixture, local STUN parsing, relay smoke and desktop relay TLS sync. No physical phone legacy/slide visual check, real WAN relay/NAT traversal, device interrupted-write recovery or physical network-change resync was run. Implementation 59/59 (100.0%), verification 28/59 (47.5%). The older notes below describe earlier builds.

- Optimized Ubuntu package and minified Pocket release APK are in Downloads. PRISM-daily-driver.sha256 verifies both. The package binaries match the active user-local installation. Desktop and app launchers point to the local install. The older system package was left intact.
- Pocket signer matched before in-place replacement. Installed bytes matched the signed file. Cold launch took 1327 ms. The test pairing and reverse forward were removed. Background login serving is opt-in and was not enabled in the user profile.
- Evidence includes tests/wireless.py, tests/reader_library.py, tests/daily_pdf.py, tests/academic_slides.py and the local .dev/final logs and captures. The desktop wrapper flagged an Xvfb DRI3 warning because it contained the word “error”. GTK logs contained only the two software-rendering warnings. No hardware acceleration claim.
- This session found the Android SDK at the prior runtime path, compiled the Kotlin code, built and signed a release APK, installed it over the matching certificate and observed a 1024 ms cold launch. Before the legacy PPT device check, ADB reported the phone as unauthorized, so no new on-device checks ran. The final signed APK in `release/` is newer than the installed build and is not yet installed.
- The remaining acceptance work is in I and P above. Advanced authoring, other ports, Creative Studio and Nexus remain deferred. No stable release was published.
