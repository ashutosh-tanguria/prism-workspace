"""Independent producers and readers. Run with python-docx, python-pptx and openpyxl."""
import base64
import json
from PIL import Image
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile
from docx import Document
from pptx import Presentation
from openpyxl import Workbook, load_workbook

exe = Path(sys.argv[1]).resolve()
def convert(op, dest, src, success=True):
    result = subprocess.run([exe, "convert", "office-" + op, dest, src],
                            capture_output=True, timeout=10, env={"PATH": "/nonexistent"})
    assert (result.returncode == 0) == success, result.stderr

with TemporaryDirectory() as tmp:
    root = Path(tmp)
    doc = Document()
    doc.add_paragraph("Test π & <hello>")
    doc.add_page_break()
    doc.add_heading("Results", 1)
    doc.add_paragraph().add_run("Important").bold = True
    doc.save(root / "in.docx")
    image = root / "badge.png"
    Image.new("RGBA", (40, 20), (255, 0, 0, 128)).save(image)
    deck = Presentation()
    for title in ("Second", "First"):
        slide = deck.slides.add_slide(deck.slide_layouts[0])
        slide.shapes.title.text = title
        slide.shapes.add_picture(str(image), 914400, 914400, 1828800, 914400)
        slide.notes_slide.notes_text_frame.text = "Notes " + title
    deck.save(root / "in.pptx")
    book = Workbook()
    book.active["A1"] = 7
    book.active["B2"] = "=A1*2"
    book.create_sheet("More")["A1"] = "π & <hello>"
    book.save(root / "in.xlsx")
    for ext in ("docx", "pptx", "xlsx"):
        src = root / ("in." + ext)
        project = root / (ext + ".prism")
        dest = root / ("out." + ext)
        convert("import", project, src)
        data = json.loads(project.read_bytes())
        pages = data["pages"]
        if ext == "docx":
            assert pages[0]["body"] == "Test π & <hello>"
            assert pages[1]["body"] == "# Results\n**Important**"
        if ext == "pptx":
            assert [p["body"].rstrip() for p in pages] == ["Second", "First"]
            assert pages[0]["notes"] == "Notes Second"
            pages[1]["notes"] = "Revised notes & π"
            for p in pages:
                picture = p["layers"][0]
                assert (picture["pw"], picture["ph"]) == (40, 20)
                assert base64.b64decode(picture["pixels"])[:4] == bytes([0, 0, 128, 128])
                picture["x"] = 225
                picture["rotation"] = 1
            pages.reverse()
            for p in pages:
                p["body"] = p["body"].rstrip()
        if ext == "xlsx":
            assert pages[1]["cells"]["A1"] == "π & <hello>"
            pages[0]["cells"]["A1"] = "8"
        else:
            pages[0]["body"] += " & edited"
        project.write_text(json.dumps(data))
        convert("export", dest, project)
        convert("export", dest, project, False)
        reopened = root / ("new-" + ext)
        convert("import", reopened, dest)
        copy = json.loads(reopened.read_bytes())["pages"]
        assert [(p["body"], p["cells"]) for p in pages] == [(p["body"], p["cells"]) for p in copy]
        if ext == "docx":
            assert Document(dest).paragraphs[0].text == pages[0]["body"]
        if ext == "pptx":
            with ZipFile(dest) as package:
                assert len([n for n in package.namelist() if n.startswith("ppt/media/")]) == 1
            picture = copy[0]["layers"][0]
            assert (picture["pw"], picture["ph"]) == (20, 40)
            assert abs(picture["x"] - 225) < .01
            assert Presentation(dest).slides[0].shapes[1].image.size == (20, 40)
            assert copy[0]["notes"] == "Revised notes & π"
            assert Presentation(dest).slides[0].notes_slide.notes_text_frame.text == "Revised notes & π"
            assert Presentation(dest).slides[0].shapes[0].text == "First & edited"
        if ext == "xlsx":
            sheet = load_workbook(dest).active
            assert sheet["A1"].value == 8 and sheet["B2"].value == "=A1*2"
    with ZipFile(root / "bad.zip", "w") as z:
        z.writestr("../escape", "x")
    convert("import", root / "bad", root / "bad.zip", False)
    assert not (root / "bad").exists()
