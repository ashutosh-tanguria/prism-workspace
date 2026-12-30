"""Exercise real Word drawings without an Office application or network."""
import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile
from docx import Document
from docx.shared import Pt
from PIL import Image

exe = Path(sys.argv[1]).resolve()
def convert(op, dest, src, ok=True):
    result = subprocess.run([exe, "convert", "office-" + op, dest, src],
                            capture_output=True, timeout=15, env={"PATH": "/nonexistent"})
    assert (result.returncode == 0) == ok, result.stderr

with TemporaryDirectory() as tmp:
    root = Path(tmp)
    doc = Document()
    image = root / "red.png"
    Image.new("RGB", (40, 20), "red").save(image)
    p = doc.add_paragraph("Before π ")
    p.add_run().add_picture(str(image), width=Pt(72))
    p.add_run(" between & ")
    p.add_run().add_picture(str(image), width=Pt(108))
    p.add_run(" after").bold = True
    doc.add_page_break()
    doc.add_paragraph("Next").add_run().add_picture(str(image), width=Pt(36))
    doc.save(root / "input.docx")
    project = root / "edit.prism"
    convert("import", project, root / "input.docx")
    data = json.loads(project.read_bytes())
    first, second = data["pages"]
    assert first["body"] == "Before π [[image:1]] between & [[image:2]]** after**"
    assert second["body"] == "Next[[image:1]]"
    first["body"] = "Changed [[image:2]] middle [[image:1]] end"
    first["layers"][0]["w"] = 80
    project.write_text(json.dumps(data))
    dest = root / "result.docx"
    convert("export", dest, project)
    reopened = Document(dest)
    assert [s.width.pt for s in reopened.inline_shapes] == [108, 80, 36]
    assert reopened.paragraphs[0].text == "Changed  middle  end"
    with ZipFile(dest) as z:
        assert len([n for n in z.namelist() if n.startswith("word/media/")]) == 1
    convert("import", root / "again", dest)
    pages = json.loads((root / "again").read_bytes())["pages"]
    assert pages[0]["body"] == "Changed [[image:1]] middle [[image:2]] end"
    assert pages[1]["body"] == second["body"]
    with ZipFile(dest) as src, ZipFile(root / "external.docx", "w") as out:
        for name in src.namelist():
            content = src.read(name)
            if name.endswith("document.xml.rels"):
                content = content.replace(b'Target="media/', b'TargetMode="External" Target="https://invalid.example/')
            out.writestr(name, content)
    convert("import", root / "unsafe", root / "external.docx", False)
    assert not (root / "unsafe").exists()
