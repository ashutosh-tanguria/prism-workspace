# PRISM native project v1

A .prism file is one UTF-8 JSON object. Import creates a local copy under a new Project: key in workspace.sqlite. Local edits use a conditional update against the previous serialized value. A conflicting or failed write leaves the tab dirty. Export to a fresh .prism path to preserve the in-memory version. Reopen the stored version through Spaces after an interruption. A SQLite trigger stores the previous committed value in project_previous. Use Open previous save to create a separate project. Deleting the source removes its previous version. Uncommitted edits remain vulnerable during debounce.

Both the input and compact serialization must fit 32 MiB. The parser uses a depth limit of 16. Numbers for enumerations must be integral, including when serialized as doubles. Text limits are UTF-8 bytes. Unknown fields have no defined semantics.

|Object|Required fields|
|---|---|
|Root|prism = 1, kind 0–3 (document, slides, artboard, sheet), layout 0–7, pages array of 1–100 pages|
|Page|body ≤65536, notes ≤16384, paper 0–6, font 0–2, layers array of 0–64 objects in paint order, cells object|
|Cells|Optional uppercase A1 through H20 keys with string values ≤1024 each. Leading equals denotes a formula. Editor permits up to 1024 characters, autosave enforces the UTF-8 byte limit.|
|Layer|type 0–4 (box, ellipse, text, visual signature, image), text ≤4096, x and y −1200 through 1200, w and h 1 through 1600 in points|
|Image additions|pw and ph integer 1–1024, pixels canonical base64 of exactly pw × ph × 4 premultiplied BGRA bytes, row major. Optional rotation 0–3 clockwise quarter turns, flip and fade 0 or 1, all default zero. Bounds describe the displayed rectangle.|

Layout order is A4, Letter, Widescreen, Standard 4:3, Square, A3, A5, Legal. Paper order is Porcelain, Ivory, Burgundy, Midnight, Forest, Ruled, Dot grid. Font order is Sans, Serif, Monospace. See ui/create/model.h for point sizes and colors.

```json
{"prism":1,"kind":0,"layout":0,"pages":[{"body":"# Hello","notes":"","paper":0,"font":0,"layers":[],"cells":{}}]}
```

Document pages may include header and footer strings up to 512 bytes each, and margin 0 (standard), 1 (narrow) or 2 (wide). The editor limits new header and footer fields to 80 characters.
