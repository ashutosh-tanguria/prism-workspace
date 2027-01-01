# PRISM daily driver

## 0.1.1 · 1 January 2027

Use the [Ubuntu guide](docs/INSTALL.md) and [current limitations](docs/RELEASE-0.1.1.md). Read PDFs and images locally, export selected pages and keep source files. Use Office preview when available and Edit copy for simple content. Verify exports before sharing. Refresh indexed folders after changes and back up the workspace alongside linked files.

For phone transfers use a dedicated folder. USB file copies were checked with a sample PDF. LAN transport was checked with a test client through the phone. Pocket and automatic sync remain experimental. Earlier checklists below describe previous builds.

---

## Stopped · 1 January 2027 · source `ce553dc`

Installed versions unchanged. Pocket ODT/ODS content copies passed focused JVM interchange checks. Keep originals for layout and embedded content. ODP support here covers text extraction. Desktop file properties can report partial totals. Treat desktop PDF filling as experimental pending GTK integration and saved-copy checks. No new device, WAN, security or performance qualification. Resume details are in PROGRESS.md.

## Development source · 1 January 2027

Desktop PDF Studio can write a flattened searchable copy using installed Tesseract models. Keep the original for forms, links, signatures and local ink. Check recognition before relying on search. In the outline editor prefix nested entries with >, for example `>2: Methods`. Pocket supports blank-page insertion and ordered extraction such as `3-1,2`. Studio picture masks are editable in PRISM projects and baked into Office image copies. These development changes have no new installed-device or daily-driver acceptance evidence.

Desktop users should refresh previously indexed folders for the v4 file identity check. In Spaces use the selection menu for equal spacing or alignment. In Pocket Connect, set paths before pairing to restrict the first transfer. Leaving paths blank syncs all files. Cancelling one pass keeps scheduling enabled. A second device needs a new invitation. Loopback checks do not establish WAN reachability.

## Current evaluation

The 59 items below follow the brief’s six feature sections in order. Each bullet has equal weight. **V** means implemented with representative evidence. **I** means implemented but missing representative verification. **P** means partial and earns no implementation credit. Verification counts V only. Delivery is tracked separately. This is a daily-use evaluation, independent of the larger Zenith ledger.

Stopped by request on `development/prism-integration-1231` after source `273ba37` (preserving prior `4c44392` work). The daily-driver ledger remains **59/59 implemented and 31/59 verified**; no new daily-driver verification was claimed. The wider Phase I estimated functional completion is **8.57%** (24/280 scoped rows built: 8 verified, 16 implemented but unverified, 253 partial, 3 blocked; 91.43% remaining). Full roadmap weighted implementation and verification are **8.95/100 and 3.51/100**. See COMPLETION.md for the separate counting methods. This session added PDF overlays/backgrounds/split, Files grid/list and archives, recursive filename/path search, index failure tracking, Space folder/video cards, project print, presenter notes, single-page double-tap zoom, movable guides and numeric formula functions; UI/device acceptance remains open.

Since the previous pause, Spaces gained directed label exchange, section frames, board recovery and direct receipt. Reader and Pocket work added PDF link actions, OCR correction, explicit PR2W invitations and pairing credential migration. These additions do not establish device, provider recovery, WAN or fidelity evidence. No new installation. Resume at the authoring handoff in PROGRESS.md.

Historical pause at `4e35b12` (desktop source `6e2f129`) on 31 December 2026. The latest desktop connector editor and recent Pocket, library and board changes have no new functional evidence. Prior V counts apply only to the recorded workflows. See [the wider ledger](COMPLETION.md) for full product scope.

| Area | V | I | P | Implemented | Verified |
|---|---:|---:|---:|---:|---:|
| PDF | 6 | 3 | 0 | 100% | 66.7% |
| Lectures | 3 | 3 | 0 | 100% | 50.0% |
| Wireless | 5 | 9 | 0 | 100% | 35.7% |
| Interface | 6 | 6 | 0 | 100% | 50.0% |
| Pocket | 5 | 3 | 0 | 100% | 62.5% |
| Spaces and files | 6 | 4 | 0 | 100% | 60.0% |
| Total | 31 | 28 | 0 | 100% | 52.5% |

**Implementation 59/59 (100.0%) · verification 31/59 (52.5%).** Implementation credit means the behavior and representative code paths exist, including local tests. Verification counts only V items. The counts include retained baseline evidence identified below. No score represents a general performance, fidelity or security guarantee. Cross-network, physical-device and full-fidelity checks in I items remain open.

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

1. I — Native shapes now include `rtTriangle`, `can`, `document` and flowchart aliases; labelled autoshapes; straight, elbow and curved connectors with separate start and end arrowheads; italic frames; layout/master background inheritance; and linear OMML notation for nary, delimiters, functions, accents, bars, limits, equation arrays and matrices. A generated fixture imported expected layers, `#123456` layout background and equation text, and desktop preview emitted a valid PDF; existing slide and academic fixtures passed. Desktop now imports legacy `.ppt` as a bounded text copy with clean title/bullet extraction. On the phone, the legacy `.ppt` text view and a simple `.pptx` render were opened and inspected; the rich shape/connector/equation fixture has still not been inspected on the device. Exact typography and complex layout fidelity remain approximate; Ubuntu still defaults to sandboxed Office.
2. V — Shared continuous reader and Pocket slide paging exercised.
3. I — Zoom and navigation share reader geometry. Physical smoothness remains unmeasured.
4. V — Centered presentation, stepping and Escape verified in the shared reader.
5. I — Pocket slide ink undo/redo exercised. Reopen and two-device PPTX ink persistence still need qualification.
6. V — Academic table edit, independent reopen, preview and PDF export passed. Use Edit copy to preserve source material.

### Wireless

1. I — UDP candidate discovery with a certificate pin. Local reply checked and a physical same-LAN direct TLS sync passed, but UDP LAN rediscovery was not independently exercised on the device.
2. V — Pinned TLS, first-use device credential and rejection of another client checked. The physical phone also completed pinned TLS sync on the same LAN (192.168.1.7 to 192.168.1.9) without an ADB forward. Keep the invitation private. Camera scanning remains unqualified.
3. I — Managed library mirrors files in both directions. A selected Android provider tree is mirrored under Phone. Desktop edits and desktop-created files are written back to the provider only when its bytes still match the imported baseline. A durable pending backup now allows the next reconciliation to finish or roll back an interrupted write, or preserve original bytes as a Pocket-hash sibling. Conflicts preserve a Pocket-hash copy and trigger re-import. Provider deletions do not propagate. Device qualification pending.
4. V — Interrupted PS3 upload continued from actual saved bytes. Offset download matched. Baseline PR2 still resumed matching data and restarted mismatches.
5. I — Scheduled Android sync, explicit phone folder selection, conflict-preserving write-back to the selected provider tree and optional paired-only desktop login service. One library per profile. Persisted job 39471 was observed registered and re-registered after force-stop/relaunch and app update; a timed unattended background run and provider write-back still need device qualification.
6. V — The phone received the fixture, restored page 2 of 3, displayed desktop ink and returned strokes over an ADB forward and, in a separate physical same-LAN run, over pinned TLS from 192.168.1.7 to the isolated desktop peer at 192.168.1.9.
7. I — Freehand layers merge by normalized geometry per page. Previous common strokes propagate erasures. Concurrent additions survive. Desktop rectangles, ellipses, arrows, underlines, strikethroughs, comments and sticky notes arrive as bounded read-only normalized objects and render in the paired library. Rich objects stay editable only on desktop; device qualification pending.
8. V — Physical same-LAN handoff over the paired library passed: a desktop page 2 change synced to the phone and reopened at 2/3; a phone page turn to 3/3 plus a drawn stroke synced back to the desktop SQLite library.
9. I — Divergent contents retain a Pocket-hash sibling and desktop history. New conflict paths need physical qualification.
10. I — Persistent hashes, source stamps and page baselines detect offline changes at reconciliation.
11. I — Android registers persisted periodic job 39471 with a network constraint, re-registers it on paired launch after updates or OS cleanup, and resubscribes a default-network callback while paired for a debounced resync. Desktop relay control reconnect uses exponential backoff. Extended disconnect/reconnect runs under Android power management and a physical network switch remain unverified.
12. I — STUN binding discovery (RFC 5389 XOR-MAPPED-ADDRESS/MAPPED-ADDRESS) with 15-second keepalive and a configured TCP-port candidate, a self-hosted opaque relay (`scripts/prism-relay`) with challenge-response control authentication and `O_EXCL 0600` secret creation, automatic relay reconnect and invitation candidates are implemented. Local STUN responder parsing, relay v2 auth rejection and desktop TLS sync through the relay candidate passed. Private overlays and TCP forwards remain candidates. No public STUN/NAT router or WAN relay was provisioned or exercised, so cross-network reachability is unverified; paid infrastructure was not provisioned.
13. V — Direct pinned TLS sockets work on loopback and over a physical same-LAN route. The LAN peer observed a connection from 192.168.1.7 to 192.168.1.9:39471 and completed manifest, file, page and ink sync without ADB forwarding.
14. I — Configurable TCP forwarding, STUN-mapped candidates and a self-hosted opaque relay retain end-to-end TLS. Local relay v2 smoke and desktop TLS relay sync passed. The physical phone has not yet used the relay over a WAN; the physical same-LAN direct route and earlier ADB forward checks do not establish WAN traversal. See [deployment and limits](docs/CONNECT_PROTOCOL.md).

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

1. V — Physical PDF and PPTX reading was exercised on the phone. Binary `.ppt` opened in the bounded, read-only text compatibility view and displayed the expected title and two bullets; the view never runs macros or embedded objects. Original layouts, media and animations are not shown. The simple PPTX render was also opened and inspected.
2. I — Single-finger swipes passed. Real simultaneous touch input and rotation remain unqualified.
3. V — Drew, undid and redid on both formats. Eraser now selects the nearest segment. Precise physical targeting needs checks.
4. V — Open Document and synthetic media grants exercised. Provider-specific long-term access remains unqualified.
5. V — Entered and exited Pure Mode on both formats.
6. V — Reader, file and Connect navigation exercised. The corrected dark-theme title was inspected on the paired PDF.
7. I — Wireless client and scheduled sync implemented. Untethered physical same-LAN sync and handoff passed, and persisted JobScheduler job 39471 re-registered after force-stop and app update; a timed unattended background run remains unobserved.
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

- Current delivery — optimized `~/Downloads/prism_0.1.0-daily-driver_amd64.deb` (SHA-256 `de60eabea654c4e11c0d52d49d20475b7d05ab801b6677d7726eca147036cad2`) and signed `~/Downloads/PRISM-Pocket-daily-driver.apk` (SHA-256 `0f551c5d7ad2d85b314894b7f01cc300f36e6192e25cfd7cf3aa5cac9da3c61e`) are accompanied by `~/Downloads/PRISM-daily-driver.sha256` and the APK checksum file; both combined checksums verify. The DEB extracted binaries match `release/prism` and the active `~/.local/bin/prism` (SHA-256 `70555e0392ae96c354ad20119d137f2654e81f9492241c7f438c9ed1f8f88713`); desktop entries and `prism-relay` are installed. Android release compilation passed with the recovered SDK; the APK signed with the existing `CN=PRISM Local Evaluation` certificate (SHA-256 `6cd0bffdc9cf65e6f9fec1c59f18920f4c001c08b812c4eb29499eb9ebee77de`), installed in place without clearing data, installed bytes matched, cold launch was 949 ms after install (436 ms on a later force-stop check), and no fatal AndroidRuntime error appeared. Focused checks passed `tests/wireless.py` including relay v2 auth rejection, STUN TCP-port candidate and reconnect rounds; C tests for genesis, inline, slides, project_history, project_assets, files, card_links and handoff; `tests/reader_library.py`, `tests/connect.py` and `tests/connect_resume.py`; `cargo test --locked --no-default-features --lib`; and `bash tests/refinement` (Kotlin skipped without kotlinc/JDK). `tests/slides.py`, `tests/academic_slides.py` and `tests/daily_pdf.py` were not rerun after the final changes because system Python lacked `pptx`/`cairo`; earlier passing evidence stands. Physical phone checks opened legacy `.ppt` text compatibility view and simple `.pptx` rendering, confirmed untethered same-LAN pinned TLS sync from 192.168.1.7 to isolated desktop peer 192.168.1.9, restored page 2/3 from desktop, synced page 3/3 plus a new ink stroke back to desktop SQLite, and re-registered JobScheduler job 39471 after force-stop/relaunch. Test pairing was forgotten and Wi-Fi restored to off with LTE enabled afterward. No real WAN relay/NAT traversal, device interrupted-write recovery or physical network-change resync was run. Implementation 59/59 (100.0%), verification 31/59 (52.5%). The older notes below describe earlier builds.

- Optimized Ubuntu package and minified Pocket release APK are in Downloads. PRISM-daily-driver.sha256 verifies both. The package binaries match the active user-local installation. Desktop and app launchers point to the local install. The older system package was left intact.
- Pocket signer matched before in-place replacement. Installed bytes matched the signed file. Cold launch took 1327 ms. The test pairing and reverse forward were removed. Background login serving is opt-in and was not enabled in the user profile.
- Evidence includes tests/wireless.py, tests/reader_library.py, tests/daily_pdf.py, tests/academic_slides.py and the local .dev/final logs and captures. The desktop wrapper flagged an Xvfb DRI3 warning because it contained the word “error”. GTK logs contained only the two software-rendering warnings. No hardware acceleration claim.
- This session found the Android SDK at the prior runtime path, compiled the Kotlin code, built and signed a release APK, installed it over the matching certificate and observed a 1024 ms cold launch. Before the legacy PPT device check, ADB reported the phone as unauthorized, so no new on-device checks ran. The final signed APK in `release/` is newer than the installed build and is not yet installed.
- The remaining acceptance work is in I and P above. Advanced authoring, other ports, Creative Studio and Nexus remain deferred. No stable release was published.

### Development branch after 3694cb9
Historical daily-only counts and installed artifacts apply to the previous build. The new Desktop Studio and sheet changes are development source, unverified in the UI. No new installation or device verification.

Pocket integration is compile-checked only. Use Home or Tools to enter the scanner and PDF Studio. Search opens matching Notebook, Spaces, scans and reader targets. Files manages local imports and restore. Connect supplies the existing paired library for queued copies. No new device, LAN, WAN or offline acceptance evidence.

Desktop output now includes direct printing without local ink, offline signature reports and a separate pixel removal workflow. End-to-end printing, certificate trust and redaction security remain unverified. Use an exported marked PDF when printing annotations.

Desktop OpenDocument editing and export now support explicit content-only copies. Compatibility preview and source retention remain necessary for layout-sensitive documents.

Desktop Sheets now supports references such as =SUM('Actual cost'!A1:A8), explicit Rename, and Freeze at the selected cell. Filters temporarily suspend frozen rows. UI verification is deferred.

Sheet chart controls are on the scrollable formatting toolbar. A new selection replaces the current chart on that sheet. Column, line and horizontal bar charts use labels and up to six value columns. Pie and doughnut charts use one value column. Unverified.

Wireless → Transfers and previous versions on desktop and Connect → Transfer history on Pocket show paired changes. Restored copies do not rewind the live folder. New Pocket PDF and editor interactions are source-only, without device acceptance.

Spaces exchange (unverified) — Export a Space containing notes, files and strokes, transfer the .prismspace, then import a local copy. Pocket supports Share with files and Send with files. Check links, page targets, connectors, drawing and offline reopening on both platforms during qualification. Snapshots include the linked file contents.

Pocket library changes awaiting qualification include search into Office and PDF contents, bulk copy/sync, Space links, ZIP creation and extraction, Incoming subfolder moves and restore. Moving a file can require relinking. Camera auto capture rearms when the document leaves view. Provider writes save transfer-history revisions. Switching provider folders merges the Phone library into the new tree. Device acceptance remains unchanged.
