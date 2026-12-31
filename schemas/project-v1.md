# PRISM native project v1

A .prism file is one UTF-8 JSON object. Import creates a local copy under a new Project: key in workspace.sqlite. Local edits use a conditional update against the previous serialized value. A conflicting or failed write leaves the tab dirty. Export to a fresh .prism path to preserve the in-memory version. Reopen the stored version through Spaces after an interruption. A SQLite trigger stores the previous committed value in project_previous. Use Open previous save to create a separate project. Deleting the source removes its previous version. Uncommitted edits remain vulnerable during debounce.

Both the input and compact serialization must fit 32 MiB. The parser uses a depth limit of 16. Numbers for enumerations must be integral, including when serialized as doubles. Text limits are UTF-8 bytes. Unknown fields have no defined semantics.

|Object|Required fields|
|---|---|
|Root|prism = 1, kind 0–3 (document, slides, artboard, sheet), layout 0–7, pages array of 1–100 pages|
|Page|body ≤65536, notes ≤16384, paper 0–6, font 0–2, layers array of 0–64 objects in paint order, cells object|
|Cells|Up to 200,000 uppercase A1 through XFD1048576 keys per sheet with string values ≤1024 UTF-8 bytes each. Missing keys denote empty cells.|
|cellTypes|Optional parallel object keyed by existing cell addresses. Values are text, number, boolean, formula, date, error or blank.|
|cellStyles|Optional integers 0–15 keyed by existing cells. Add 1 for bold, 2 for fill, and one of 0 (general), 4 (decimal), 8 (percent), 12 (calendar date). Numeric serials retain time fractions. All worksheets share the same date1904 flag, 0 by default or 1 for the 1904 epoch.|
|Layer|type 0–4 (box, ellipse, text, visual signature, image), text ≤4096, x and y −1200 through 1200, w and h 1 through 1600 in points|
|Image additions|pw and ph integer 1–1024, pixels canonical base64 of exactly pw × ph × 4 premultiplied BGRA bytes, row major. Optional rotation 0–3 clockwise quarter turns, flip and fade 0 or 1, all default zero. Bounds describe the displayed rectangle.|

Layout order is A4, Letter, Widescreen, Standard 4:3, Square, A3, A5, Legal. Paper order is Porcelain, Ivory, Burgundy, Midnight, Forest, Ruled, Dot grid. Font order is Sans, Serif, Monospace. See ui/create/model.h for point sizes and colors.

```json
{"prism":1,"kind":0,"layout":0,"pages":[{"body":"# Hello","notes":"","paper":0,"font":0,"layers":[],"cells":{}}]}
```

Document pages may include header and footer strings up to 512 bytes each, and margin 0 (standard), 1 (narrow) or 2 (wide). The editor limits new header and footer fields to 80 characters.

## Sheets

Each page is a worksheet. Its body is the tab name. In cells without a type, leading equals denotes a formula. An explicit text type preserves numeric strings and literal leading equals. Booleans use TRUE or FALSE, formulas include the initial equals sign and date cells retain the ISO text from XLSX. Number-format codes and styled numeric dates are outside this subset. A leading apostrophe in the editor forces literal text and is removed on storage.

The address box jumps directly to any valid cell. Shift plus arrows or Shift-click expands a selection. Ctrl+C copies displayed single-line values. Ctrl+V accepts plain tab-separated values and treats incoming formulas as text. Clipboard operations support 8192 fields and 1 MiB. CSV export bounds the rectangular output at two million cells and 32 MiB. PDF export tiles worksheets into 8-column by 20-row pages with a 128-page limit per sheet. Large sparse sheets should use XLSX or PRISM export.
