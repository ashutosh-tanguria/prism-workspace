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

    # Excel shared formulas have one expression and sparse follower cells.
    from zipfile import ZipFile
    shared = Workbook()
    for address in ['Z5', 'AA5', 'AA6']:
        shared.active[address] = '=1'
    shared.save(root / 'base.xlsx')

    def group(master, follower):
        with ZipFile(root / 'base.xlsx') as src, ZipFile(root / 'group.xlsx', 'w') as dst:
            for name in src.namelist():
                data = src.read(name)
                if name == 'xl/worksheets/sheet1.xml':
                    data = data.replace(b'<f>1</f>', master, 1).replace(b'<f>1</f>', follower)
                dst.writestr(name, data)

    master = b'<f t="shared" ref="Z5:AA6" si="3">SUM($A5:Y$5)+$B$1+Z4+1.25</f>'
    follower = b'<f t="shared" si="3"/>'
    group(master, follower)
    convert('office-import', 'group.prism', 'group.xlsx')
    convert('office-export', 'expanded.xlsx', 'group.prism')
    expanded = load_workbook(root / 'expanded.xlsx').active
    assert expanded['AA6'].value == '=SUM($A6:Z$5)+$B$1+AA5+1.25'
    assert expanded['AA5'].value == '=SUM($A5:Z$5)+$B$1+AA4+1.25'
    assert expanded['Z6'].value is None
    for invalid in [master.replace(b'AA6', b'AA5'), master.replace(b'Z4', b'XFD4'),
                    master.replace(b'SUM', b'WEBSERVICE'), follower]:
        group(invalid, follower)
        convert('office-import', 'invalid.prism', 'group.xlsx', False)

    from openpyxl.utils.datetime import MAC_EPOCH, WINDOWS_EPOCH
    for epoch in (MAC_EPOCH, WINDOWS_EPOCH):
        dates = Workbook()
        dates.epoch = epoch
        for sheet in (dates.active, dates.create_sheet('Second')):
            sheet['A1'] = datetime.date(2024, 2, 29)
            sheet['A1'].font = Font(bold=True)
            sheet['B1'] = '=A1+1'
            sheet['B1'].number_format = 'mm-dd-yy'
        dates.save(root / 'dates.xlsx')
        convert('office-import', 'dates.prism', 'dates.xlsx')
        loaded = json.loads((root / 'dates.prism').read_bytes())
        for page in loaded['pages']:
            assert page['cellStyles'] == {'A1': 13, 'B1': 12}
            assert page.get('date1904', 0) == (epoch == MAC_EPOCH)
        convert('office-export', 'calendar.xlsx', 'dates.prism')
        reopened = load_workbook(root / 'calendar.xlsx')
        assert reopened.epoch == epoch
        for sheet in reopened:
            assert sheet['A1'].value.date() == datetime.date(2024, 2, 29)
            assert sheet['A1'].font.bold and sheet['B1'].value == '=A1+1'
            assert sheet['B1'].number_format == 'mm-dd-yy'
        loaded['pages'][0]['date1904'] = int(epoch != MAC_EPOCH)
        (root / 'mixed.prism').write_text(json.dumps(loaded))
        convert('office-export', 'mixed.xlsx', 'mixed.prism', False)
        (root / 'dates.prism').unlink()
        (root / 'calendar.xlsx').unlink()
