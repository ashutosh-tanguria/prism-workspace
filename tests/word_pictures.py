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
    doc.sections[0].header.paragraphs[0].text = "Title & π"
    doc.sections[0].footer.paragraphs[0].text = "Original"
    doc.save(root / "input.docx")
    project = root / "edit.prism"
    convert("import", project, root / "input.docx")
    data = json.loads(project.read_bytes())
    first, second = data["pages"]
    assert first["body"] == "Before π [[image:1]] between & [[image:2]]** after**"
    assert second["body"] == "Next[[image:1]]"
    assert first["header"] == second["header"] == "Title & π"
    second.update(footer="Page two", margin=1)
    first["body"] = "Changed [[image:2]] middle [[image:1]] end"
    first["layers"][0]["w"] = 80
    project.write_text(json.dumps(data))
    dest = root / "result.docx"
    convert("export", dest, project)
    reopened = Document(dest)
    assert len(reopened.sections) == 2
    assert reopened.sections[0].footer.paragraphs[0].text == "Original"
    assert reopened.sections[1].footer.paragraphs[0].text == "Page two"
    assert reopened.sections[1].left_margin.pt < reopened.sections[0].left_margin.pt
    assert [s.width.pt for s in reopened.inline_shapes] == [108, 80, 36]
    assert reopened.paragraphs[0].text == "Changed  middle  end"
    with ZipFile(dest) as z:
        assert len([n for n in z.namelist() if n.startswith("word/media/")]) == 1
    convert("import", root / "again", dest)
    pages = json.loads((root / "again").read_bytes())["pages"]
    assert pages[0]["body"] == "Changed [[image:1]] middle [[image:2]] end"
    assert pages[1]["margin"] == 1 and pages[1]["footer"] == "Page two"
    assert pages[1]["body"] == second["body"]
    with ZipFile(dest) as src, ZipFile(root / "external.docx", "w") as out:
        for name in src.namelist():
            content = src.read(name)
            if name.endswith("document.xml.rels"):
                content = content.replace(b'Target="media/', b'TargetMode="External" Target="https://invalid.example/')
            out.writestr(name, content)
    convert("import", root / "unsafe", root / "external.docx", False)
    assert not (root / "unsafe").exists()

    doc = Document()
    doc.add_heading("Supplies", 1)
    table = doc.add_table(rows=2, cols=3)
    table.cell(0, 0).text = "Item"
    table.cell(1, 0).text = "Pencil & paper"
    table.cell(1, 1).text = "19"
    doc.add_paragraph("End")
    doc.save(root / "table.docx")
    convert("import", root / "grid", root / "table.docx")
    grid = json.loads((root / "grid").read_bytes())
    page = grid["pages"][0]
    assert page["body"] == "# Supplies\n|Item|||\n|Pencil & paper|19||\nEnd"
    page["body"] = page["body"].replace("19", "24")
    (root / "grid").write_text(json.dumps(grid))
    convert("export", root / "edited.docx", root / "grid")
    edited = Document(root / "edited.docx")
    assert edited.tables[0].cell(1, 1).text == "24"
    assert [p.text for p in edited.paragraphs] == ["Supplies", "End"]
    table.cell(0, 0).merge(table.cell(0, 1))
    doc.save(root / "merged.docx")
    convert("import", root / "expanded", root / "merged.docx")
    expanded = json.loads((root / "expanded").read_bytes())
    assert expanded["pages"][0]["body"] == "# Supplies\n|Item|||\n|Pencil & paper|19||\nEnd"
