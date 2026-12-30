"""Isolated synthetic FTS maintenance and query timing, excluding UI debounce."""
import os
from pathlib import Path
import sqlite3
import statistics
import subprocess
import sys
import tempfile
import time

with tempfile.TemporaryDirectory() as root:
    folder = Path(root) / "library"
    folder.mkdir()
    for i in range(400):
        (folder / f"{i}.md").write_text(f"# Review {i}\n" + "Document reference. " * 160 +
                                       ("coastal fieldwork" if i % 10 == 0 else "urban study"))
    def refresh():
        subprocess.run([sys.argv[1], "convert", "index", "local", folder],
                       env=dict(os.environ, XDG_DATA_HOME=root), check=True)
    refresh()
    db = sqlite3.connect(Path(root) / "prism/search.sqlite")
    query = "SELECT path,snippet(docs,2,'‹','›','…',12),stamp FROM docs WHERE docs MATCH ? ORDER BY rank LIMIT 60"
    times = []
    for i in range(101):
        start = time.perf_counter_ns()
        rows = db.execute(query, ('"coastal"*',)).fetchall()
        times.append((time.perf_counter_ns() - start) / 1e6)
        assert len(rows) == 40 and "‹coastal›" in rows[0][1]
    print(f"400 docs, 40 hits, first query {times[0]:.3f} ms, warm median {statistics.median(times[1:]):.3f} ms")
    (folder / "0.md").unlink()
    (folder / "10.md").write_text("changed")
    refresh()
    assert db.execute("SELECT count(*) FROM docs").fetchone()[0] == 399
    assert len(db.execute(query, ('"coastal"*',)).fetchall()) == 38
    # Unchanged rows must never consume the next batch. Symlinks stay excluded.
    for i in range(410):
        (folder / f"extra-{i}.txt").write_text("additional record")
    (folder / "link.md").symlink_to(folder / "1.md")
    refresh()
    assert db.execute("SELECT count(*) FROM docs").fetchone()[0] == 799
    refresh()
    assert db.execute("SELECT count(*) FROM docs").fetchone()[0] == 809
    (folder / "1.md").unlink()
    (folder / "1.md").symlink_to(folder / "2.md")
    refresh()
    assert db.execute("SELECT count(*) FROM docs").fetchone()[0] == 808
