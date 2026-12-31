"""Independent lecture deck producer and verifier. No Office process on PATH."""
import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from pptx import Presentation
from pptx.dml.color import RGBColor
from pptx.enum.shapes import MSO_SHAPE
from pptx.enum.text import PP_ALIGN
from pptx.util import Pt


def lecture(target):
    deck = Presentation()
    slide = deck.slides.add_slide(deck.slide_layouts[1])
    slide.background.fill.solid()
    slide.background.fill.fore_color.rgb = RGBColor.from_string("F4FAFE")
    slide.shapes.title.text = "Statistics • Lecture 3"
    slide.placeholders[1].text = "Sample means\nConfidence intervals"
    slide.notes_slide.notes_text_frame.text = "Discuss both populations"
    slide = deck.slides.add_slide(deck.slide_layouts[5])
    slide.shapes.title.text = "Grouped observations"
    table = slide.shapes.add_table(3, 2, Pt(60), Pt(140), Pt(600), Pt(180)).table
    table.columns[0].width, table.columns[1].width = Pt(400), Pt(200)
    table.rows[0].height = Pt(40)
    for row, data in enumerate([["Cohort", "Mean"], ["Control & baseline", "3.5"], ["Treatment", "4.5"]]):
        for col, value in enumerate(data):
            table.cell(row, col).text = value
    label = slide.shapes.add_textbox(Pt(60), Pt(360), Pt(600), Pt(60))
    label.text = "Δ = 1.0"
    paragraph = label.text_frame.paragraphs[0]
    paragraph.alignment = PP_ALIGN.CENTER
    run = paragraph.runs[0]
    run.hyperlink.address = "https://example.invalid/never-load"
    run.font.size, run.font.bold = Pt(24), True
    run.font.color.rgb = RGBColor.from_string("126545")
    group = slide.shapes.add_group_shape()
    bar = group.shapes.add_shape(MSO_SHAPE.RECTANGLE, Pt(80), Pt(450), Pt(60), Pt(15))
    bar.fill.solid()
    bar.fill.fore_color.rgb = RGBColor.from_string("2658BA")
    group.left, group.width = Pt(160), Pt(240)
    deck.save(target)


def check(exe, root):
    def convert(op, source, target):
        subprocess.run([exe, "convert", "office-" + op, root / target, root / source],
                       check=True, timeout=10, env={"PATH": "/nonexistent"})

    lecture(root / "lecture.pptx")
    convert("import", "lecture.pptx", "lecture.prism")
    source = (root / "lecture.pptx").read_bytes()
    subprocess.run([exe, "convert", "slide-preview", root / "lecture.pdf", root / "lecture.pptx"],
                   check=True, timeout=15, env={"PATH": "/nonexistent"})
    assert (root / "lecture.pptx").read_bytes() == source
    assert b"never-load" not in (root / "lecture.prism").read_bytes()
    assert b"/URI" not in (root / "lecture.pdf").read_bytes()
    extracted = subprocess.check_output(["pdftotext", "-layout", root / "lecture.pdf", "-"]).decode()
    pages = extracted.split("\f")
    assert len(pages) == 3 and "Statistics" in pages[0] and "Confidence intervals" in pages[0]
    assert "Control & baseline" in pages[1] and "4.5" in pages[1] and "Δ = 1.0" in pages[1]
    data = json.loads((root / "lecture.prism").read_bytes())
    assert data["layout"] == 3
    first, second = data["pages"]
    assert first["slideBackground"] == "#F4FAFE"
    assert first["body"] == "Statistics • Lecture 3\nSample means\nConfidence intervals"
    title, content = first["slideFrames"]
    assert title["last"] == content["first"] == 1 and content["last"] == 3
    assert title["y"] + title["h"] <= content["y"] + 1
    assert first["notes"] == "Discuss both populations"
    table, label, bar = second["layers"]
    assert table["tableCols"][0] == 2 * table["tableCols"][1]
    assert len(table["tableRows"]) == 3 and table["text"].count("\t") == 3
    assert label["align"] == 1 and label["bold"] == 1 and label["ink"] == "#126545"
    assert abs(label["size"] - 24 * 800 / 720) < .01
    assert bar["fill"] == "#2658BA" and abs(bar["w"] - 240 * 800 / 720) < .01
    assert abs(bar["x"] - 160 * 800 / 720) < .01
    table["text"] = table["text"].replace("4.5", "4.8")
    (root / "edited.prism").write_text(json.dumps(data))
    convert("export", "edited.prism", "saved.pptx")
    slide = Presentation(root / "saved.pptx").slides[1]
    table = next(s.table for s in slide.shapes if s.has_table)
    assert table.cell(2, 1).text == "4.8" and table.cell(1, 0).text == "Control & baseline"
    assert abs(table.columns[0].width / table.columns[1].width - 2) < .001
    convert("import", "saved.pptx", "reopen.prism")
    reopened = json.loads((root / "reopen.prism").read_bytes())
    assert reopened["pages"][1]["layers"][0]["text"].endswith("4.8")


if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        check(Path(sys.argv[1]).resolve(), Path(tmp))
