"""Exercise PRISM layout presets and native PPTX objects without an Office runtime."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from pptx import Presentation
from pptx.enum.shapes import MSO_SHAPE
from pptx.util import Pt

exe = Path(sys.argv[1]).resolve()


def convert(op, source, target):
    subprocess.run([exe, "convert", "office-" + op, target, source],
                   check=True, timeout=10, env={"PATH": "/nonexistent"})


with tempfile.TemporaryDirectory() as d:
    folder = Path(d)
    deck = Presentation()
    slide = deck.slides.add_slide(deck.slide_layouts[6])
    slide.shapes.add_shape(MSO_SHAPE.RECTANGLE, Pt(10), Pt(20), Pt(80), Pt(80))
    slide.shapes.add_textbox(Pt(25), Pt(35), Pt(200), Pt(50)).text = "Label"
    slide.shapes.add_shape(MSO_SHAPE.OVAL, Pt(300), Pt(160), Pt(50), Pt(50))
    deck.save(folder / "in.pptx")
    convert("import", folder / "in.pptx", folder / "copy.prism")
    project = json.loads((folder / "copy.prism").read_bytes())
    page = project["pages"][0]
    assert [obj["type"] for obj in page["layers"]] == [0, 2, 1]
    assert page["body"] == "" and page["layers"][1]["text"] == "Label"
    page["body"] = "# Quarterly review\nOne & two\nNext steps"
    page["layers"][1].update(text="Revised π", x=73)
    project["layout"] = 3
    project["pages"] = [dict(page, slideLayout=i, paper=i, font=i % 3) for i in range(4)]
    (folder / "edited.prism").write_text(json.dumps(project))
    convert("export", folder / "edited.prism", folder / "out.pptx")
    saved = Presentation(folder / "out.pptx")
    assert (saved.slide_width, saved.slide_height) == (Pt(800), Pt(600))
    for i, current in enumerate(saved.slides):
        shapes = current.shapes
        assert shapes[-2].text == "Revised π" and shapes[-2].left == Pt(73)
        assert shapes[-1].auto_shape_type == MSO_SHAPE.OVAL
        assert shapes[-3].auto_shape_type == MSO_SHAPE.RECTANGLE
        if i:
            assert shapes[0].text == "Quarterly review"
            assert shapes[1].text == "One & two\nNext steps"
            if i == 3:
                assert shapes[0].left + shapes[0].width < shapes[1].left
            else:
                assert shapes[0].top + shapes[0].height < shapes[1].top
    convert("import", folder / "out.pptx", folder / "reopened.prism")
    result = json.loads((folder / "reopened.prism").read_bytes())
    assert result["layout"] == 3 and len(result["pages"]) == 4
    for i, p in enumerate(result["pages"]):
        assert (p["slideLayout"], p["paper"], p["font"]) == (i, i, i % 3)
        assert p["body"] == page["body"] and p["layers"][1]["text"] == "Revised π"
        assert [obj["type"] for obj in p["layers"]] == [0, 2, 1]
