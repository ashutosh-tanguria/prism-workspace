"""Real converter tests on generated local data. Requires Pillow, qpdf, Poppler."""
import pathlib as pl, subprocess as sp, tempfile, sys, zipfile, json, wave, time
from PIL import Image,ImageDraw
exe=pl.Path(sys.argv[1]).resolve()
def convert(op,dest,*files,ok=True):
    result=sp.run([exe,'convert',op,dest,*files],capture_output=True,timeout=20,cwd=root)
    assert (result.returncode==0)==ok,(op,result.stderr[:180])
    if ok: assert (root/dest).exists()
def count(path):
    sp.run(['qpdf','--check',path],cwd=root,check=True,capture_output=True)
    return int(sp.check_output(['qpdf','--show-npages',path],cwd=root))
with tempfile.TemporaryDirectory() as tmp:
    root=pl.Path(tmp)
    for i in range(2):
        im=Image.new('RGB',(960,540),['#203964','#ffeeaa'][i])
        ImageDraw.Draw(im).text((100,120),str(i+1))
        im.save(root/f'{i}.png')
    convert('images-pdf','Study π.pdf','0.png','1.png')
    assert count('Study π.pdf')==2
    convert('merge','merged.pdf','Study π.pdf','Study π.pdf')
    assert count('merged.pdf')==4
    convert('pages','reordered.pdf','merged.pdf','4,1,4')
    assert count('reordered.pdf')==3
    convert('render','preview.png','reordered.pdf','1')
    assert Image.open(root/'preview.png').getpixel((5,5))[:3]==(255,238,170)
    convert('insert','insert.pdf','Study π.pdf','reordered.pdf','1')
    convert('replace','replace.pdf','Study π.pdf','reordered.pdf','2')
    assert count('insert.pdf')==5 and count('replace.pdf')==4
    convert('replace','invalid.pdf','Study π.pdf','reordered.pdf','3',ok=False)
    convert('words','words.tsv','Study π.pdf')
    assert '###PAGE###' in (root/'words.tsv').read_text()
    convert('compress' ,'compressed.pdf','merged.pdf')
    convert('rotate','rotated.pdf','merged.pdf','2')
    convert('count','n','merged.pdf')
    assert (root/'n').read_text().strip()=='4'
    convert('mini','thumb.png','merged.pdf')
    convert('jpeg','α.jpg','0.png')
    convert('png','new.png','α.jpg','480')
    assert Image.open(root/'new.png').size==(480,270)
    (root/'data.csv').write_text('a,b\n1,"text, with commas"\n')
    convert('csv-sheet','sheet.prism','data.csv')
    assert json.loads((root/'sheet.prism').read_text())['pages'][0]['cells']['B2']=='text, with commas'
    (root/'long.csv').write_text('x\n'*21)
    convert('csv-sheet','lost.prism','long.csv',ok=False)
    convert('csv-json' ,'records.json','data.csv')
    convert('json-csv','new.csv','records.json')
    assert (root/'data.csv').read_text()==(root/'new.csv').read_text()
    convert('format-json','pretty.json','records.json')
    (root/'bad').write_text('broken')
    for op in ['merge','format-json','render','png','list']:
        convert(op,'fail','bad',ok=False)
        assert not (root/'fail').exists()
    for name in ('../traversal','/absolute','ok/file.txt'):
        (root/'test.zip').unlink(missing_ok=True)
        with zipfile.ZipFile(root/'test.zip','w') as f:f.writestr(name,'ok')
        convert('list','listing'+name.split('/')[-1],'test.zip')
        convert('extract','out'+name.split('/')[-1],'test.zip',ok=name.startswith('ok'))
    assert not (root/'traversal').exists()
    assert (root/'outfile.txt/ok/file.txt').read_text()=='ok'
    (root/'link').symlink_to('bad')
    for name in ('link','bad'):convert('merge',name,'merged.pdf',ok=False)
    assert (root/'bad').read_text()=='broken'
    print('Converter fidelity, metadata, no-clobber, malformed inputs and archive boundaries passed.')
