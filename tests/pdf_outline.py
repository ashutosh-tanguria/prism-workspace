"""Check nested destinations, insertion and all-or-nothing validation."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    def convert(op, output, *args, valid=True):
        result = subprocess.run([exe, "convert", op, output, *args], cwd=tmp, capture_output=True)
        assert (result.returncode == 0) == valid, result.stderr
        assert (Path(tmp) / output).exists() == valid

    convert("pdf-create", "source.pdf", "5|A4")
    convert("pdf-create", "insert.pdf", "1|Letter")
    marks = [dict(depth=d, page=i+1, title=f"Section {i+1} π")
             for i, d in enumerate([0, 1, 2, 1, 0])]
    patch = Path(tmp) / "patch.json"
    patch.write_text(json.dumps(dict(bookmarks=marks)))
    convert("pdf-bookmarks-set", "tree.pdf", "source.pdf", patch)
    convert("pdf-bookmarks-get", "tree.json", "tree.pdf")
    assert json.loads((Path(tmp)/"tree.json").read_text())["bookmarks"] == marks
    convert("pdf-insert", "edited.pdf", "tree.pdf", "insert.pdf", "2")
    convert("pdf-bookmarks-get", "edit.json", "edited.pdf")
    for mark in marks[1:]:
        mark["page"] += 1
    assert json.loads((Path(tmp)/"edit.json").read_text())["bookmarks"] == marks
    for bad in [[marks[1]], [marks[-1]], marks[:1]*501]:
        patch.write_text(json.dumps(dict(bookmarks=bad)))
        convert("pdf-bookmarks-set", "bad.pdf", "source.pdf", patch, valid=False)
