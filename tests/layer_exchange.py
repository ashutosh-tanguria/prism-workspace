"""Exercise the native converters without compatibility helpers."""
import base64
import json
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import ZipFile
from xml.etree import ElementTree as ET

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)

    def convert(op, out, src, success=True):
        result = subprocess.run([exe, "convert", op, root/out, root/src],
                                capture_output=True, env={"PATH": "/nonexistent"}, timeout=10)
        assert (result.returncode == 0) == success, result.stderr

    bounds = dict(x=40, y=35, w=160, h=80)
    picture = dict(bounds, type=4, text="", pw=8, ph=8, mask=1, opacity=60,
                   pixels=base64.b64encode(bytes([0, 0, 255, 255])*64).decode(),
                   rotation=1, frameRotation=25, flipH=1)
    label = dict(bounds, type=2, text="Hello & π", rotation=315, opacity=0.65, flipV=1)
    page = dict(body="Heading", notes="Speaker", paper=0, font=0, layers=[picture, label], cells={})
    project = dict(prism=1, kind=1, layout=2, pages=[page])
    (root/"source").write_text(json.dumps(project))
    convert("office-export", "deck.pptx", "source")
    with ZipFile(root/"deck.pptx") as z:
        ET.fromstring(z.read("ppt/slides/slide1.xml"))
    convert("office-import", "copy", "deck.pptx")
    pic, text = json.loads((root/"copy").read_text())["pages"][0]["layers"]
    assert pic["frameRotation"] == 25 and pic["flipH"] == 1
    pixels = base64.b64decode(pic["pixels"])
    assert pixels[3] == 0 and pixels[4*(8*4+4)+3] == 153
    assert text["rotation"] == 315 and text["flipV"] == 1 and text["opacity"] == .65
    convert("odf-export", "bad.odp", "source", False)
    assert not (root/"bad.odp").exists()
    for layer in page["layers"]:
        for key in ["flipH", "flipV", "frameRotation", "rotation"]:
            layer.pop(key, None)
    project["layout"] = 3
    (root/"plain").write_text(json.dumps(project))
    convert("odf-export", "deck.odp", "plain")
    convert("office-import", "odpcopy", "deck.odp")
    copy = json.loads((root/"odpcopy").read_text())
    assert copy["layout"] == 3
    slide = copy["pages"][0]
    assert slide["body"] == page["body"] and slide["notes"] == page["notes"]
    image, caption = slide["layers"]
    assert caption["text"] == label["text"] and caption["x"] == 40
    assert image["pixels"] == pic["pixels"] and image["w"] == 160
    with ZipFile(root/"deck.odp") as src, ZipFile(root/"remote.odp", "w") as dst:
        for key in src.namelist():
            data = src.read(key)
            if key == "content.xml":
                data = data.replace(b'Pictures/', b'https://example.invalid/')
            dst.writestr(key, data)
    convert("office-import", "remote", "remote.odp", False)

    formulas = {"A1": '=CONCAT("A1,π;[.B1]""!",B2)',
                "A2": '=IF(B2>1,"x]:[.y","हिन्दी")',
                "A3": '=SUM($B$1:B2)', "A4": '=LOG10(B2)'}
    sheet = dict(body="Data", notes="", layers=[], cells={**formulas, "B2": "10"})
    (root/"book").write_text(json.dumps(dict(prism=1, kind=3, layout=1, pages=[sheet])))
    for op, suffix in [("odf-export", "ods"), ("office-export", "xlsx")]:
        convert(op, "book."+suffix, "book")
        convert("office-import", suffix+"copy", "book."+suffix)
        cells = json.loads((root/(suffix+"copy")).read_text())["pages"][0]["cells"]
        for key, expr in formulas.items():
            assert cells[key] == expr, (suffix, cells[key], expr)

    page.update(body="^c # Notes\n**//__~~π & café~~__//**", notes="", layers=[])
    (root/"doc").write_text(json.dumps(dict(prism=1, kind=0, layout=0, pages=[page])))
    convert("office-export", "styles.docx", "doc")
    with ZipFile(root/"styles.docx") as z:
        document = ET.fromstring(z.read("word/document.xml"))
        run = next(node for node in document.iter() if node.tag.endswith("}r")
                   and "café" in "".join(node.itertext()))
        tags = {node.tag.split("}")[-1] for node in run.iter()}
        assert {"b", "i", "u", "strike"} <= tags
    convert("office-import", "doc-copy", "styles.docx")
    assert json.loads((root/"doc-copy").read_text())["pages"][0]["body"] == page["body"]

    sheet["cells"] = {"A1": "North", "B1": "12", "A2": "South", "B2": "30"}
    for plot, tag in [(1, "pieChart"), (2, "doughnutChart"), (3, "barChart")]:
        sheet["chart"] = dict(col=0, row=0, count=2, series=1, line=0, plot=plot)
        (root/"plot").write_text(json.dumps(dict(prism=1, kind=3, layout=1, pages=[sheet])))
        convert("office-export", tag+".xlsx", "plot")
        with ZipFile(root/(tag+".xlsx")) as z:
            chart = ET.fromstring(z.read("xl/charts/chart1.xml"))
            assert chart.find(".//{*}"+tag) is not None
            assert (chart.find(".//{*}catAx") is None) == (plot != 3)
        convert("office-import", tag, tag+".xlsx")
        imported = json.loads((root/tag).read_text())["pages"][0]
        assert imported["chart"] == sheet["chart"]
