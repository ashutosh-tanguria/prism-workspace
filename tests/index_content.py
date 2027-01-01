"""Isolated recursive index correctness, including same-mtime replacements."""
import json
import os
import sqlite3
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import ZipFile

with tempfile.TemporaryDirectory() as home:
    root = Path(home) / "library"
    folder = root / "notes"
    folder.mkdir(parents=True)
    project = folder / "notes.prism"
    project.write_text(json.dumps({"pages": [dict(body="Harbor", notes="Voyage",
        layers=[dict(text="Lighthouse", pixels="OmittedPixels")], cells={"C4": "Anchor"})]}))
    with ZipFile(folder/"deck.pptx","w") as deck:
        deck.writestr("ppt/notesSlides/notesSlide1.xml","<t>Captain</t>")
    file = folder / "item.md"
    file.write_text("OldItem")
    invalid = folder / "retry.prism"
    invalid.write_text("invalid")
    def refresh():
        subprocess.run([sys.argv[1],"convert","index","local",root,"tree"], check=True,
                       env=dict(os.environ,XDG_DATA_HOME=home))
    refresh()
    db = sqlite3.connect(Path(home)/"prism/search.sqlite")
    def hits(term):
        return db.execute("select count(*) from docs where docs match ?",(term,)).fetchone()[0]
    assert all(hits(term) == 1 for term in ("Harbor","Voyage","Lighthouse","Anchor","Captain","OldItem"))
    assert not hits("OmittedPixels")
    assert db.execute("select count(*) from failed").fetchone()[0] == 1
    db.execute("insert into docs values(?,?,?)",("/outside",0,"irrelevant"))
    db.commit()
    rows = db.execute("select rowid,path from docs order by rowid").fetchall()
    refresh()
    assert db.execute("select rowid,path from docs order by rowid").fetchall() == rows
    stamp = file.stat().st_mtime_ns
    replacement = folder/"replacement"
    replacement.write_text("NewItem")
    os.utime(replacement, ns=(stamp,stamp))
    replacement.replace(file)
    invalid.write_text('{"pages":[{"body":"Recovered"}]}')
    refresh()
    assert hits("NewItem") and not hits("OldItem") and hits("Recovered")
    assert not db.execute("select count(*) from failed").fetchone()[0]
