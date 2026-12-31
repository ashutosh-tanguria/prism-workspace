"""Run with system Python, cairo and qpdf. Optionally keep the generated GUI fixture."""
import cairo
import pathlib
import subprocess
import sys
import tempfile

binary = sys.argv[1]
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    source = pathlib.Path(sys.argv[2]) if len(sys.argv)>2 else root/'reader.pdf'
    assert not source.exists()
    surface = cairo.PDFSurface(str(source), 600, 800)
    c = cairo.Context(surface)
    for page in range(1, 521):
        c.move_to(20, 32)
        c.show_text('LateKeyword' if page == 520 else f'Page {page}')
        for row in range(24):
            c.move_to(24, 60 + row*25)
            c.show_text('a useful lecture note on continuous scrolling and reading')
        c.show_page()
    surface.finish()
    def convert(op, name, *args):
        target = root/name
        subprocess.run([binary,'convert',op,target,source,*args],check=True)
        return target
    result = convert('words','last.tsv','513','544').read_text()
    assert 'LateKeyword' in result and result.startswith('1\t513\t')
    crop = convert('crop','crop.pdf','520:10,20,30,5')
    boxes = subprocess.check_output(['pdfinfo','-f','519','-l','520','-box',crop],text=True)
    assert [list(map(float,line.split()[-4:])) for line in boxes.splitlines() if 'CropBox:' in line] == [[0,0,600,800],[30,240,480,720]]
    print('Passed late text window and selective crop')
