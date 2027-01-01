# PRISM for Windows x64 • Developer preview

Extract the entire ZIP to a new folder on Windows 11 x64. Run PRISM.exe. This unsigned preview uses the Windows PDF renderer and GDI+ with a statically linked Rust worker. No additional runtime installation is intended. Use trusted, small local files. Decoding is synchronous and can pause the window.

Open a PDF with Reader and navigate with Page Up and Page Down. Files also accepts JPEG, PNG and UTF-8 text, Markdown, CSV and JSON (2 MiB for text, 128 MiB maximum input). With an image open, PDF Studio exports a new PDF to an unused path on NTFS. Double-click an entry in Spaces to revisit a file from this session. The list disappears on exit.

Grey sections are unavailable. For portable conversions run `./prism-core.exe --help` in PowerShell. Desktop GTK editing, persistent boards, indexing and Connect remain outside this preview. See the Windows workflow for the MSVC x64 build and automated smoke checks. Interactive keyboard, accessibility and display scaling checks remain open.
