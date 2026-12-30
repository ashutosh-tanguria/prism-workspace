# Known issues

Office and FFmpeg are absent on the test host. Large text preview capped at 2 MiB. See PROGRESS.md for gate status.

## Handoff
- Xvfb produced transient GTK zero-width warnings on Zen changes. Portal/file chooser integration unverified. Peek return and spreadsheet focus fixes need retest. Earlier sheet screenshot showed formulas after focus loss.
- Authoring is a partial source-and-preview editor. Sheets are 8×20 with limited direct numeric formulas. Imported projects are separate copies. Raster artboards lose selectable source content. No verified PDF redaction or certificate signing.
- Search indexing is manual and capped. Connect is one-file LAN only. No physical Android or LAN validation. The desktop release binary predates Genesis, no deb verified.
