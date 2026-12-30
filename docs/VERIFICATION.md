# Ascension verification • 2026-12-30 IST

## Desktop

Ubuntu 26.04 amd64, X11 on Xvfb with GSK Cairo. The images below are from the unpacked DEB with the official SVG and generated QA fixtures. Earlier screenshots in the parent directory are historical. No Wayland, KDE, assistive technology, real fullscreen window manager, high-DPI or installed launcher sign-off.

|Burgundy Noir|Ivory Mist|
|---|---|
|![Dark reader](screenshots/ascension/reader-dark.png)|![Light reader](screenshots/ascension/reader-light.png)|
|![Pure with annotation palette](screenshots/ascension/palette.png)|![Document Studio](screenshots/ascension/document.png)|
|![Presentation Studio](screenshots/ascension/slides.png)|![Artboard](screenshots/ascension/artboard.png)|
|![Connected cards on Canvas](screenshots/ascension/canvas.png)|The mixed-page layout preserves aspect ratios but uses the opening page as its spacing reference.|

- Confirmed Ctrl+Shift+F, Ctrl+Shift+Z, F9, Page Down, Escape restoration, top-edge and F10 reveal. Tested continuous wheel scrolling and two-page spread with a six-page QA PDF. Ink test covered old pen, new highlighter, undo, redo and page return. Text selection and title highlighting tested after Ctrl+F extraction. Color inversion and docking need broader checks.
- The original Orbit project was copied from the isolated test database. Drag, resize, flip, fade, rotation and object order were exercised. Tested sheet focus and editing B4 to =B2*B3. Native harness checks PDF, PNG and JSON round trips, conflict refusal and CSV quoting, including the original report with UTF-8 bullets. Recovery covers committed snapshots. Uncommitted writes can be lost.
- Converter tests exercised merge, reorder, insert, replace, rotate, text boxes, compression, raster conversions, CSV/JSON and malformed input. Index maintenance exercised separately. No secure redaction or certificate signing engine is integrated.
- Checked launcher syntax, project MIME cache in a temporary directory, exact scalable brand and eight raster icons, linked library availability, checksums, extracted binary identity and real launch. No system installation or publishing.
- Unverified remote CI. Native test coverage is in the Python scripts and C harnesses. cargo test currently has no Rust unit tests.

## Android and Connect

One authorized Android 15 (API 35) phone, 720×1600, 320 dpi. Installed the signed evaluation build using ADB update mode. Never uninstalled or cleared app data. Checked system app details for PRISM and launcher asset, actual splash, dark and light surfaces, file picker, PDF page change and Pure, portrait and landscape, app resume, image, editable text, video preview, system share chooser and local Spaces drawing with undo and redo. Native image picker and PDF creation yielded a one-page file that passed qpdf --check. No external share sent.

Actual Wi-Fi on a private LAN, desktop Rust PR1 host and Android client. Compared both six-digit codes before each approval. Android hard-link publication initially failed and was replaced with a serialized move in private storage. Verified a 38,433-byte six-page PDF into Incoming, opened it, sent it back, and compared the complete bytes. The first pre-approval phone cancellation left the desktop waiting. After polling peer closure both sides stopped and the automated loopback cancellation check passed. The first camera scan reached approval but lost ADB during verification. A new QR succeeded through receipt. Invitations and camera frames are excluded from the repository.

Remaining gates include in-flight interruption and cleanup under load, interrupted receipt recovery, long-running media, process recreation, TalkBack, additional Android versions, physical stylus, production signing and update testing. Transport testing used the same Rust engine as the desktop panel. The GTK panel itself was visually checked offline.
