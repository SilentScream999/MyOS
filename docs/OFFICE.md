# Wyzar Quill and Ledger

Search Start for Quill or Ledger, or open a file in Explorer. Explorer
respects saved default apps and lists both editors in Open with.
Both editors launch maximized with the taskbar visible. Use Restore in
the title bar to return to a resizable window.

| App | Default file | Other formats |
| --- | --- | --- |
| Quill | Word document (.docx) | Markdown (.md), plain text (.txt) |
| Ledger | Excel workbook (.xlsx) | Single-sheet CSV (.csv) |

Both apps use Ctrl+N for New, Ctrl+O for Open, Ctrl+S for Save and
Ctrl+Shift+S for Save As. Hover over a toolbar icon for its name and
shortcut. Ctrl+Z undoes an edit and Ctrl+Y redoes it. Both apps prompt
before discarding unsaved changes.

Use the chevron at the right of the toolbar to hide or show the filename
row. An amber dot marks unsaved edits in compact mode. In narrow Quill
windows, File still offers New, Open and Save As, and Edit includes Find.

## Fonts and sizes

Select text in Quill or a cell range in Ledger. Open the family dropdown
beside Help or Sheet, then choose a size in points. The dropdown supports
the arrow keys, Enter and Escape. Quill also applies a choice at the caret
to the next text you type. In narrow windows the tool icons move to the
next row.

Both apps render Selawik, DejaVu Sans, DejaVu Serif and DejaVu Sans Mono.
The size menu offers 8, 9, 10, 11, 12, 13, 14, 16 and 18 pt. Imported
direct font names and sizes are retained in DOCX and XLSX. An amber
name indicates an unavailable family rendered using Selawik. The editors
use the closest available screen size (11–24 pixels) and simulate bold
and italic. They do not embed fonts or resolve every theme or inherited
style. Other computers need the selected font installed for identical glyphs.

The checked-in font atlas is generated from the fonts in `assets/fonts`.
Run `python3 tools/bake_ui_font.py --office` in WSL with FreeType
to regenerate it. The standard desktop atlas uses the same tool without
the flag.

## Formatting

In the editor, select text or cells and choose **Format** beside the saved
indicator. In compact mode use **View > Format text** or **View > Format
cells**. Changes apply immediately. Choose Done or press Escape to close
the panel. Ctrl+Z undoes a change.

In Save As, the Format button switches the filename extension. You can
also type the full name. Saving without an extension uses the selected
format. The editors build output in memory and use atomic file replacement.

## Quill

Drag to select text. Title, Heading, List and Quote change the current
paragraph. Ctrl+B, Ctrl+I and Ctrl+U toggle bold, italic and underline.
Use Ctrl+F to find, Ctrl+H to replace and Ctrl+G to jump to a line.

The white editing page displays heading sizes and inline styling. Choose
View > Show markup to work with the underlying markers. The bottom bar
shows word count and zoom controls. Ctrl+P opens the reading preview. Scroll with the wheel or Page Up and Page Down.
Escape returns to editing. Quill uses ** pairs for bold, __ for italics
and ++ for underlining. The latter two are Quill conventions. Lists use a
literal dash. Plain text and Markdown saves include the markers.

The Format panel includes bold, italic, underline, strikethrough, size,
text colour, highlight and paragraph alignment. Colour, size and strike
can also be set before typing. Alignment applies to whole paragraphs.
The reading preview uses the same formatting as the editor.

Save as DOCX to keep rich formatting. Quill writes highlights as Word
run shading. It reads both shading and named Word highlights. Unchanged
paragraphs can reuse their original XML. On edited paragraphs Quill
retains the original run and paragraph properties where possible, including
font names and spacing. Wyzar may display spacing, inherited styles and pagination differently
from Word. Markdown and plain text store only text
and markers.

When Quill detects complex content such as tables, drawings, hyperlinks
or tracked revisions, it offers a simplified Save As copy and refuses to
replace the original path. Keep the original when layout matters.

## Ledger

Click a cell and type to replace it. Enter or another click opens existing
contents for editing. The formula bar shows the source. Enter commits
and moves down, Tab moves right and Escape cancels the draft. Use the
arrow keys to navigate, or the Narrow and Widen tools to adjust column
width on screen.

Drag or use Shift+click or Shift+arrows to select a rectangle. Ctrl+C,
Ctrl+X and Ctrl+V work on cells or on selected text in the formula bar.
A rectangular paste uses tab-separated columns and newline-separated rows.
References are copied literally. Delete clears the selected range.
Undo restores a range edit in one step.

Use Format to apply text styles, size, text and fill colours, alignment,
thin borders or number formats to the selection. Ctrl+B, Ctrl+I and Ctrl+U
also apply to the whole selection. Number formats include whole numbers,
two decimal places and percentages with zero or two decimal places.
They change the display without changing the value used in formulas.
Formatted blank cells retain their style when filled. Clipboard transfers
and CSV exports contain values and formulas only.

Enter 12 in A1 and 34 in A2. Select A3 and click Sum, then Enter.
A3 shows 46. Edit A1 to recalculate the result. Formulas support decimal
numbers, cell references including $A$1, parentheses, +, -, *, /, and
SUM, AVERAGE, MIN, MAX and COUNT over a single rectangular range.
Use the bottom arrows to switch worksheets and New sheet to add one.
The View menu controls gridlines and column width.
Save as XLSX to keep multiple sheets.

Ledger reads shared and inline strings and stores formulas as Excel
formulas. It retains existing style references, unrelated package parts,
and worksheet data outside the cell grid where supported. Excel recalculates
written formulas on opening. Custom number formats, theme colours, border
details and conditional formatting may look different in Ledger. Dates
may appear as serial numbers. Unsupported functions, cross-sheet formulas,
cycles and invalid operations can display #ERROR. Array and shared formulas
are rejected on import. Charts, filters and merged cells have no editing UI.

## Limits and testing

- The desktop font supports printable ASCII. Use up to 64 KiB of text
  and formatting markers in Quill. Ledger supports up to 12 sheets, each
  with 100 rows, 26 columns and 63 ASCII characters per cell.
- Quill stores up to 4,096 run records per session with a document.
  Ledger supports up to 4,096 records per style table. Unusual OOXML
  structures may be rejected or simplified.
- CSV handles quoted commas and doubled quotes. Saving normalizes line
  endings to LF and writes the used rectangle. Multiline CSV fields
  are unsupported.
- Office packages use ZIP with stored or Deflate entries. The package
  reader accepts up to 256 entries and 8 MiB expanded. Legacy binary
  formats, encrypted documents, and macro-enabled formats are unsupported.
- These editors cover a subset of Office features. Work on copies of
  important files and check the result in the destination application.

Run `make test-office` for sanitizer checks. With python-docx and
openpyxl installed, `make test-office-interop` generates independent
fixtures and verifies the resulting documents with those libraries.
