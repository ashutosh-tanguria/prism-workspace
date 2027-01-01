# Security and privacy

Experimental software. Use trusted inputs and keep backups. Use [GitHub private vulnerability reporting](https://github.com/ashutosh-tanguria/prism-workspace/security/advisories/new) for sensitive findings. Please coordinate disclosure with the maintainers before publishing details. Review focuses on the latest experimental build and main. Older previews have no maintenance guarantee. Include version, affected operation and minimal synthetic reproduction. Keep private paths, documents, QR invitations, keys, logs and transferred data out of public issues.

- Desktop local state under XDG_DATA_HOME/prism (normally ~/.local/share/prism) includes workspace.sqlite and search.sqlite. Notes, projects, paths, ink, drafts and extracted snippets can be readable there. There is no application-level encryption. Clearing history does not erase projects or the search database. Clear the text index separately.
- Recursive indexing can include nested files. Refresh selected folders after changes. Extraction and thumbnail jobs use host parsers, resource limits and temporary files. Process separation does not guarantee sandboxing. Interrupted jobs can leave temporary data.
- Worker exports use sibling staging and no-replace publication. Genesis exports create new files exclusively. Unexpected termination can leave an incomplete file. Text saves check file identity. Project commits compare prior serialized content. Notes, board and ink writes lack equivalent multi-window conflict detection.
- Archive extraction rejects links, nonregular entries and traversal, with file count and expanded byte limits. CSV values can still be interpreted by external spreadsheets. Review untrusted cells before opening exported data elsewhere.
- Follow docs/CONNECT_PROTOCOL.md. Compare codes privately, keep the panel open and choose a dedicated receive folder. Check for partial files after forced cancellation. Invitations are secrets. Paired library sync can run repeatedly. Restrict shared paths before pairing. Keep experimental relay and WAN options off.
- A drawn signature has no certificate semantics. Covering text or flattening a page is unsuitable for redaction. No independent security review has been completed. Windows preview files are decoded in process.

## Clearing the local text index

The text index is separate from history and project files. To clear it in the desktop
app, open **Settings**, choose **Power User**, then select **Clear text index**. The
button removes indexed document rows and leaves the original files and projects in
place. Close an active indexing job first if the button reports that the index is busy.

For a synthetic check, create a temporary folder with `before.txt` containing a unique
word such as `prism-index-demo`, index the folder, and search for that word. Use **Clear
text index**, then search again. The match should disappear while `before.txt` remains
on disk. Re-indexing the folder should recreate the match. Do not use personal files or
real document paths for this check.

On Linux the database is normally `$XDG_DATA_HOME/prism/search.sqlite` or
`~/.local/share/prism/search.sqlite`. The app action is preferred because it clears the
`docs` table and vacuums the database without touching workspace history or originals.
