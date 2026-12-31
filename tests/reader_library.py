"""Headless marked export and recursive Spotlight on a disposable profile."""
import os
from pathlib import Path
import sqlite3
import subprocess as sp
import sys
import tempfile
import cairo

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    data = root/'prism'
    data.mkdir()
    tree = root/'Course'
    week = tree/'Week'
    week.mkdir(parents=True)
    (week/'notes.md').write_text('relativity')
    (week/'hidden').symlink_to(data)
    (tree/'.private').write_text('private')
    pdf = week/'lecture.pdf'
    doc = cairo.PDFSurface(str(pdf),400,300)
    cr = cairo.Context(doc)
    for n in range(2):
        cr.move_to(20,30)
        cr.show_text('Spectroscopy')
        cr.show_page()
    doc.finish()
    def convert(*args):
        sp.run([sys.argv[1],'convert',*args],env=dict(os.environ,XDG_DATA_HOME=tmp),check=True)
    with sqlite3.connect(data/'workspace.sqlite') as db:
        db.execute('create table state(k text primary key,v text,t integer)')
        st = pdf.stat()
        db.execute('insert into state values(?,?,0)',(f'ink:{pdf}:{st.st_size}:{int(st.st_mtime)}:2',
            '[[{"tool":1,"width":12},0.2,0.5,0.8,0.5],[{"tool":7,"note":"Marked"},0.1,0.8]]'))
    output = root/'annotated.pdf'
    convert('annotated-pdf',output,pdf)
    sp.run(['qpdf','--check',output],check=True,stdout=sp.DEVNULL)
    pages = sp.check_output(['pdftotext',output,'-']).split(b'\x0c')
    assert b'Marked' not in pages[0] and b'Marked' in pages[1]
    assert b'Marked' not in sp.check_output(['pdftotext',pdf,'-'])
    convert('index','local',tree,'tree')
    with sqlite3.connect(data/'search.sqlite') as db:
        assert db.execute("select count(*) from docs").fetchone()==(2,)
        assert db.execute("select path from docs where docs match 'relativity'").fetchone()==(str(week/'notes.md'),)
        (week/'notes.md').unlink()
        convert('index','local',tree,'tree')
        assert db.execute("select count(*) from docs").fetchone()==(1,)
    print('Annotated export, original preservation, recursive search and refresh passed')
