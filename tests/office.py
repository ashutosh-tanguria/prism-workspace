"""Optional integration test. Requires python-pptx, Impress, Bubblewrap and Poppler."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from subprocess import run
from sys import argv
from tempfile import TemporaryDirectory

from pptx import Presentation

exe = Path(argv[1]).resolve()
with TemporaryDirectory() as directory:
    root = Path(directory)
    deck = root / "Study π (1).PPTX"
    slides = Presentation()
    for title in ("First slide", "Second slide"):
        slides.slides.add_slide(slides.slide_layouts[0]).shapes.title.text = title
    slides.save(deck)
    original = deck.read_bytes()

    def preview(op, output):
        return run([exe, "convert", op, output, deck], cwd=root,
                   capture_output=True, timeout=110)

    with ThreadPoolExecutor(2) as pool:
        jobs = [pool.submit(preview, "office", "deck.pdf"),
                pool.submit(preview, "space-office", "card.png")]
        for job in jobs:
            result = job.result()
            assert result.returncode == 0, result.stderr
    text = run(["pdftotext", root / "deck.pdf", "-"], check=True, capture_output=True)
    assert all(title in text.stdout for title in (b"First slide", b"Second slide"))
    assert (root / "card.png").read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
    run([exe, "convert", "space-office", "second.png", deck, "2"], cwd=root,
        check=True, timeout=110)
    assert (root / "second.png").read_bytes() != (root / "card.png").read_bytes()
    for page in ("1", "2"):
        run([exe, "convert", "space-mini", f"pdf-{page}.png", "deck.pdf", page],
            cwd=root, check=True, timeout=30)
    assert (root / "pdf-1.png").read_bytes() != (root / "pdf-2.png").read_bytes()
    assert deck.read_bytes() == original
    saved = (root / "deck.pdf").read_bytes()
    assert preview("office", "deck.pdf").returncode != 0
    assert (root / "deck.pdf").read_bytes() == saved
    deck.write_bytes(b"")
    assert preview("office", "empty.pdf").returncode != 0
    assert not (root / "empty.pdf").exists()
