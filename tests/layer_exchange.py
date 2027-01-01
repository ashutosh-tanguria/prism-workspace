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
