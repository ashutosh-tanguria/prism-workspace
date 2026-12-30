"""Synthetic XLSX / CSV imports, sparse edits and independent XLSX reopen."""
import datetime
import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from openpyxl import Workbook, load_workbook
from openpyxl.styles import Font, PatternFill

exe = Path(sys.argv[1]).resolve()
with TemporaryDirectory() as tmp:
    root = Path(tmp)

    def convert(op, out, src, success=True):
        result = subprocess.run([exe, 'convert', op, root / out, root / src],
                                capture_output=True, timeout=10, env={'PATH': '/nonexistent'})
        assert (result.returncode == 0) == success, result.stderr

    book = Workbook(iso_dates=True)
    ws = book.active
    ws['AA2000'] = 2.5
    ws['AA2000'].font = Font(bold=True)
    ws['AA2000'].fill = PatternFill('solid', fgColor='FFFFE599')
    ws['AA2000'].number_format = '0.00%'
    ws['B1'] = '007'
    ws['C3'] = '8'
    ws['G7'] = '=literal'
    ws['G7'].data_type = 's'
    ws['H10'] = True
    ws['A4'] = datetime.date(2025, 12, 1)
    ws['AB2000'] = '=SUM($AA$2000:AA2001)'
    ws['XFD1048576'] = '#DIV/0!'
    book.save(root / 'in.xlsx')
    convert('office-import', 'sheet.prism', 'in.xlsx')
    project = json.loads((root / 'sheet.prism').read_bytes())
    page = project['pages'][0]
    assert page['cellTypes']['G7'] == 'text'
    assert page['cellStyles']['AA2000'] == 11
    page['cellStyles']['AB2000'] = 4
    page['cells']['AA2000'] = '3.50'
    page['cells']['H10'] = 'FALSE'
    (root / 'copy.prism').write_text(json.dumps(project))
    convert('office-export', 'copy.xlsx', 'copy.prism')
    result = load_workbook(root / 'copy.xlsx').active
    assert result['AA2000'].value == 3.5 and result['H10'].value is False
    assert result['AA2000'].font.bold and result['AA2000'].fill.fgColor.rgb == 'FFFFE599'
    assert result['AA2000'].number_format == '0.00%' and result['AB2000'].number_format == '0.00'
    convert('office-import', 'styled.prism', 'copy.xlsx')
    assert json.loads((root / 'styled.prism').read_bytes())['pages'][0]['cellStyles'] == page['cellStyles']
    for key in ['A4', 'B1', 'C3', 'G7', 'AB2000', 'XFD1048576']:
        assert (ws[key].value, ws[key].data_type) == (result[key].value, result[key].data_type)
    page['cells']['AB2000'] = '=WEBSERVICE(B1)'
    (root / 'bad.prism').write_text(json.dumps(project))
    convert('office-export', 'bad.xlsx', 'bad.prism', False)
    (root / 'table.csv').write_text('\n' * 2 + ('x\n' * 250) + ',' * 26 + '=literal,0001,9')
    convert('csv-sheet', 'table.prism', 'table.csv')
    convert('office-export', 'table.xlsx', 'table.prism')
    sheet = load_workbook(root / 'table.xlsx').active
    assert [sheet[k].value for k in ('AA251', 'AB251', 'AC251')] == ['=literal', '0001', 9]
