"""Independent OOXML fixtures and reader checks. Requires python-docx and openpyxl."""
from pathlib import Path
import sys
from zipfile import ZipFile, ZIP_DEFLATED
import docx
import openpyxl
from openpyxl.styles import Font, PatternFill, Alignment

root = Path(__file__).resolve().parents[1] / '.storage-test'
root.mkdir(exist_ok=True)


def fixtures():
    document = docx.Document()
    document.add_heading('Test & <sample>', 1)
    paragraph = document.add_paragraph()
    run = paragraph.add_run('Numbers')
    run.bold = True
    run.font.name = 'Cambria'
    run.font.size = docx.shared.Pt(13)
    run.font.color.rgb = docx.shared.RGBColor.from_string('BB3355')
    paragraph.paragraph_format.space_after = docx.shared.Pt(6)
    paragraph.add_run(' and text')
    document.save(root / 'input.docx')
    document.add_table(rows=1, cols=1).cell(0, 0).text = 'Preserve me'
    document.save(root / 'table.docx')
    book = openpyxl.Workbook()
    sheet = book.active
    sheet.title = 'Costs'
    sheet.append(['Name & role', 12, 34])
    sheet.append(['Total', '=SUM(B1:C1)'])
    sheet['B1'].font = Font(name='Cambria', bold=True)
    sheet['B1'].fill = PatternFill('solid', fgColor='FFCCEEFF')
    sheet['B1'].number_format = '0.00%'
    sheet['B1'].alignment = Alignment(vertical='top', wrap_text=True)
    sheet.column_dimensions['B'].width = 22
    book.create_sheet('More')['A1'] = 'Second'
    book.save(root / 'input.xlsx')
    # Exercise Excel's shared string representation as well as inline strings.
    with ZipFile(root / 'input.xlsx') as z, ZipFile(root / 'shared.xlsx', 'w', ZIP_DEFLATED) as w:
        for name in z.namelist():
            data = z.read(name)
            if name == 'xl/worksheets/sheet1.xml':
                data = data.replace(b't="inlineStr"><is><t>Name &amp; role</t></is>', b't="s"><v>0</v>')
            if name == 'xl/_rels/workbook.xml.rels':
                data = data.replace(b'</Relationships>', b'<Relationship Id="strings" Target="sharedStrings.xml" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/sharedStrings"/></Relationships>')
            if name == '[Content_Types].xml':
                data = data.replace(b'</Types>', b'<Override PartName="/xl/sharedStrings.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sharedStrings+xml"/></Types>')
            w.writestr(name, data)
        w.writestr('xl/sharedStrings.xml', '<sst xmlns="http://schemas.openxmlformats.org/spreadsheetml/2006/main"><si><t>Shared text</t></si></sst>')
    for ext in ('docx', 'xlsx'):
        raw = (root / ('input.' + ext)).read_bytes()
        (root / ('bad.' + ext)).write_bytes(raw[:-40])


def verify():
    for name in ('new.docx', 'new.xlsx', 'output.docx', 'output.xlsx'):
        with ZipFile(root / name) as z:
            assert z.testzip() is None
    document = docx.Document(root / 'new.docx')
    assert [p.text for p in document.paragraphs] == ['Chapter', 'hello world']
    assert document.paragraphs[1].runs[0].bold
    run = document.paragraphs[1].runs[0]
    assert run.font.name == "DejaVu Serif"
    assert run.font.size.pt == 14 and run.font.strike
    assert str(run.font.color.rgb) == '6546C8' and 'FFED99' in run._r.xml
    assert document.paragraphs[1].alignment == docx.enum.text.WD_ALIGN_PARAGRAPH.CENTER
    document = docx.Document(root / 'output.docx')
    assert [p.text for p in document.paragraphs] == ['Test & <sample>', 'Numbers and text edited']
    assert document.paragraphs[0].style.name == 'Heading 1'
    assert document.paragraphs[1].runs[0].bold
    run = document.paragraphs[1].runs[0]
    assert run.font.name == 'Cambria' and run.font.size.pt == 13
    assert str(run.font.color.rgb) == 'BB3355' and 'CAE3FF' in run._r.xml
    assert document.paragraphs[1].paragraph_format.space_after.pt == 6
    shifted = docx.Document(root / 'shifted.docx')
    assert shifted.paragraphs[2].paragraph_format.space_after.pt == 6
    assert shifted.paragraphs[2].runs[0].font.name == 'Cambria'
    changed = docx.Document(root / 'refont.docx').paragraphs[2].runs[0]
    assert changed.font.name == 'DejaVu Sans' and changed.font.size.pt == 12
    assert docx.Document(root / 'table.docx').tables[0].cell(0, 0).text == 'Preserve me'
    tabs = openpyxl.load_workbook(root / 'tabs.xlsx')
    assert tabs.sheetnames == ['Sheet1', 'Sheet2'] and tabs['Sheet2']['A1'].value == 'new tab'
    new = openpyxl.load_workbook(root / 'new.xlsx').active
    assert [c.value for c in new[1][:3]] == [12, '=A1*2', 'A & B']
    for sheet in (new, tabs['Sheet1']):
        for cell in (sheet['A1'], sheet['B1']):
            assert cell.font.bold and cell.font.italic and cell.font.underline == 'single'
            assert cell.font.name == "DejaVu Sans Mono"
            assert cell.font.sz == 14 and cell.font.color.rgb == 'FF1758AE'
            assert cell.fill.fgColor.rgb == 'FFB9EEDB' and cell.alignment.horizontal == 'center'
            assert cell.number_format == '0.00' and cell.border.bottom.style == 'thin'
        assert sheet['D2'].fill.fgColor.rgb == 'FFFFED99'
    book = openpyxl.load_workbook(root / 'output.xlsx')
    assert book.sheetnames == ['Costs', 'More']
    assert book.active['B1'].value == 25 and book.active['B1'].font.bold
    cell = book.active['B1']
    assert cell.font.sz == 13
    assert cell.font.name == 'Cambria' and cell.font.underline == 'single'
    assert cell.number_format == '0.00%' and cell.fill.fgColor.rgb == 'FFCCEEFF'
    assert cell.alignment.horizontal == 'center' and cell.alignment.wrap_text and cell.alignment.vertical == 'top'
    assert book.active['B2'].value == '=SUM(B1:C1)'
    assert book.active.column_dimensions['B'].width == 22
    assert book['More']['B1'].value == 'Extra'
    with ZipFile(root / 'restyled.xlsx') as z:
        assert b't="s"' in z.read('xl/worksheets/sheet1.xml')
    shared = openpyxl.load_workbook(root / 'restyled.xlsx').active['A1']
    assert shared.font.name == 'DejaVu Serif' and shared.font.sz == 11
    assert shared.value == 'Shared text' and shared.font.color.rgb == 'FF6546C8'
    print('Independent DOCX and XLSX reader checks passed')


if __name__ == '__main__':
    {'fixtures': fixtures, 'verify': verify}[sys.argv[1]]()
