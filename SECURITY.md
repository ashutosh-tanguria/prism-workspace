# Security and privacy

Experimental software. Use trusted inputs and keep backups. Report sensitive findings privately to the repository owner, using private vulnerability reporting if enabled. Include version, affected operation and minimal synthetic reproduction. Keep private paths, documents, QR invitations, keys, logs and transferred data out of public issues.

- Desktop local state under XDG_DATA_HOME/prism (normally ~/.local/share/prism) includes workspace.sqlite and search.sqlite. Notes, projects, paths, ink, drafts and extracted snippets can be readable there. There is no application-level encryption. Clearing history does not erase projects or the search database. Clear the text index separately.
- Indexing reads only the selected directory level. Reselect a folder after changes. Extraction and thumbnail jobs use host parsers, resource limits and temporary files. Process separation does not guarantee sandboxing. Interrupted jobs can leave temporary data.
- Worker exports use sibling staging and no-replace publication. Genesis exports create new files exclusively. Unexpected termination can leave an incomplete file. Text saves check file identity. Project commits compare prior serialized content. Notes, board and ink writes lack equivalent multi-window conflict detection.
- Archive extraction rejects links, nonregular entries and traversal, with file count and expanded byte limits. CSV values can still be interpreted by external spreadsheets. Review untrusted cells before opening exported data elsewhere.
- Follow docs/CONNECT_PROTOCOL.md. Compare codes privately, keep the panel open and choose a dedicated receive folder. Check for partial files after forced cancellation. Invitations are secrets. No relay, account, unattended delivery or automatic sync exists.
- A drawn signature has no certificate semantics. Covering text or flattening a page is unsuitable for redaction. No independent security review or public release sign-off has occurred.
