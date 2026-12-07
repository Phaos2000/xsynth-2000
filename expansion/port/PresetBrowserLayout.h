// GPL-2.0-or-later. Preset browser and save sheet geometry, in native window pixels
// (992x568, header included). Windows-free so the grid rules can be unit tested.
//
// Declared grid (tech-wiki eurythmy rules): module 4 px; gaps 4 (inside a group) and
// 8 (padding, between controls/regions); buttons and fields 24 high (= header buttons);
// rows 20; chips 64x16 on a 68x20 pitch; section bars 16; paragraph lines 16; 12 between groups.
// Type: 11 px content (= header preset font) and 9 px meta/chips/bars.
// Roles: an outlined button = the selected choice of a set (scope, mode); a filled chip or
// facet = an active toggle/filter; a list selection is an outline; a 2 px accent bottom edge = the primary action.
// Mixed-size text uses a common measured baseline for the row's reference font.
// Declared exceptions: (0) the list's NAME column starts after a 24 px star gutter (x 226),
// not on a chip column; (1) outer margin 10 px (the browser's 4 px module is measured from x 10), from the frozen header's right edge
// (982) mirrored on the left; (2) save-sheet NAME field 195 px = header name field;
// (3) the header itself is unchanged.
#pragma once
namespace xs::presets::layout {
struct Rect { int x, y, w, h; constexpr int r() const { return x + w; } constexpr int b() const { return y + h; }
  constexpr bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; } };
inline constexpr int Module = 4, Gap = 4, Pad = 8, Button = 24, Row = 20, Bar = 16, Line = 16;
// One group gap for every surface (browser facets and info pane, save sheet, MUTATE sheet):
// 4 inside a group, 8 between controls, 12 between groups.
inline constexpr int GroupGap = Pad + Gap;
inline constexpr int ChipW = 64, ChipH = 16, ChipPitchX = ChipW + Gap, ChipPitchY = Row;
inline constexpr int Text11 = 11, Text9 = 9;
// Frozen header columns (UiGeometry.h): BROWSE x=766, SAVE x=878, both 104x24.
inline constexpr int HeaderButtonW = 104, ColumnBrowse = 766, ColumnSave = 878, ContentRight = 982, ContentLeft = 10;
inline constexpr int HeaderField = 195, HeaderTextWidth = 177; // PresetField width and its text area at 100%

// ---- Browser overlay (covers the face below the 48 px header) ----
inline constexpr Rect Overlay{0, 48, 992, 520};
inline constexpr int TopY = 56, RegionTop = 88, RegionBottom = 528, FooterY = 536;
inline constexpr Rect LeftCol{ContentLeft, RegionTop, 184, RegionBottom - RegionTop};
inline constexpr Rect MidCol{LeftCol.r() + Pad, RegionTop, 556, RegionBottom - RegionTop};
inline constexpr Rect InfoCol{ColumnBrowse, RegionTop, ContentRight - ColumnBrowse, RegionBottom - RegionTop};
// Tag strip chip columns (8 x 64 on the 68 pitch from MidCol.x + Pad); the top bar, the
// strip and list column subdivisions derive from these edges.
inline constexpr int StripChips = 8, StripRows = 6; // the whole tag vocabulary, no paging
inline constexpr int midCol(int i) { return MidCol.x + Pad + i * ChipPitchX; }
// Top bar: ALL FACTORY USER and the favourites star one column each, SORT two, then the count.
inline constexpr Rect Search{LeftCol.x + Pad, TopY, LeftCol.w - 2 * Pad, Button}; // = the facet bars' edges
inline constexpr Rect scope(int i) { return {midCol(i), TopY, ChipW, Button}; }
inline constexpr Rect FavouritesOnly{midCol(3), TopY, ChipW, Button};
inline constexpr Rect SortButton{midCol(4), TopY, 2 * ChipPitchX - Gap, Button};
inline constexpr int CountX = midCol(6);
inline constexpr Rect Import{ColumnBrowse, TopY, HeaderButtonW, Button};
inline constexpr Rect Folder{ColumnSave, TopY, HeaderButtonW, Button};
// Left column facets: bar, then rows; groups separated by GroupGap.
inline constexpr int CategoryRows = 11, AuthorRows = 3, PackRows = 3;
inline constexpr int CategoryBarY = LeftCol.y + Pad, CategoryRowY = CategoryBarY + Bar + Gap;
inline constexpr int AuthorBarY = CategoryRowY + CategoryRows * Row + GroupGap, AuthorRowY = AuthorBarY + Bar + Gap;
inline constexpr int PackBarY = AuthorRowY + AuthorRows * Row + GroupGap, PackRowY = PackBarY + Bar + Gap;
inline constexpr Rect facetBar(int y) { return {LeftCol.x + Pad, y, LeftCol.w - 2 * Pad, Bar}; }
inline constexpr Rect facetRow(int firstY, int i) { return {LeftCol.x + Pad, firstY + i * Row, LeftCol.w - 2 * Pad, Row}; } // = the bar edges
// Tag strip: 8 chips fill the strip's inner width exactly.
inline constexpr Rect TagStrip{MidCol.x, RegionTop, MidCol.w, Pad + StripRows * ChipH + (StripRows - 1) * Gap + Pad};
inline constexpr Rect stripChip(int i) { return {midCol(i % StripChips), TagStrip.y + Pad + (i / StripChips) * ChipPitchY, ChipW, ChipH}; }
// List: one filter-to-results group with the strip (4 px apart); 4 px inset on all sides;
// rows stop one gap short of the scrollbar; text columns subdivide the strip's chip grid.
inline constexpr Rect List{MidCol.x, TagStrip.b() + Gap, MidCol.w, RegionBottom - (TagStrip.b() + Gap)};
inline constexpr Rect Scrollbar{List.r() - Pad, List.y + Row, Gap, List.h - Row - Gap};
inline constexpr Rect ListHeader{List.x + Gap, List.y + Gap, Scrollbar.x - Gap - (List.x + Gap), Row - Gap};
inline constexpr int ListRows = (List.h - Row - Gap) / Row;
inline constexpr Rect listRow(int i) { return {List.x + Gap, List.y + Row + i * Row, ListHeader.w, Row}; }
inline constexpr Rect starHit(int i) { return {List.x + Gap, listRow(i).y, 20, Row}; }
inline constexpr Rect listRowBody(int i) { auto r = listRow(i); return {r.x + starHit(i).w, r.y, r.w - starHit(i).w, r.h}; }
inline constexpr int ColStar = starHit(0).x + starHit(0).w / 2, ColName = List.x + 24, ColCategory = midCol(3) - ChipW / 4, ColAuthor = midCol(4) + ChipW / 4, ColTags = midCol(5) + 3 * ChipW / 4;
// List column widths use the quarter-chip (16 px) sub-grid, declared to balance
// NAME, CATEGORY, AUTHOR and TAGS rather than force a 60 px author column.
// Info pane
inline constexpr int InfoX = InfoCol.x + Pad, InfoValueX = InfoX + ChipPitchX, InfoW = InfoCol.w - 2 * Pad;
inline constexpr int InfoChips = 3; // 3 x 64 + 2 x 4 = 200 = InfoW
// Info pane groups (GroupGap apart): PRESET bar, name row, author line, 5 note lines | TAGS bar,
// 2 chip rows | PERFORMANCE bar, 3 rows | DETAILS bar, 2 rows. Labels 9 px caps in the chip column.
inline constexpr int InfoNoteLines = 5;
inline constexpr int InfoTagsBarY = RegionTop + Pad + Bar + Gap + Row + Line + Gap + InfoNoteLines * Line + GroupGap;
inline constexpr int InfoTagChipsY = InfoTagsBarY + Bar + Gap;
inline constexpr int InfoPerformanceBarY = InfoTagChipsY + 2 * ChipPitchY - Gap + GroupGap;
inline constexpr int InfoDetailsBarY = InfoPerformanceBarY + Bar + Gap + 3 * Row + GroupGap;
inline constexpr Rect infoChip(int i) { return {InfoX + (i % InfoChips) * ChipPitchX, InfoTagChipsY + (i / InfoChips) * ChipPitchY, ChipW, ChipH}; }
inline constexpr Rect InfoStar{InfoCol.r() - Pad - 12, RegionTop + Pad + Bar + Gap + 4, 12, 12};
// Footer mirrors the header
inline constexpr Rect Cancel{ColumnBrowse, FooterY, HeaderButtonW, Button};
inline constexpr Rect Keep{ColumnSave, FooterY, HeaderButtonW, Button};
inline constexpr Rect Mutate{Search.x, FooterY, HeaderButtonW, Button}; // left edge = search box / facet bars
inline constexpr int FooterHintX = Mutate.r() + Pad;

// ---- Modal sheets (save, MUTATE): one shared grid, centred over the dimmed face ----
// 9 columns of 64 on the 68 chip pitch. Column 0 is the label column (one label per row,
// left aligned); columns 1..8 hold the controls. Every control spans whole columns:
// sheetSpan(n) = n chips + (n - 1) gaps. Fields, notes, readouts and the tag grid span 8,
// chips 1, sheet buttons 2 (primary on the right). Sheet width = 2 pads + 9 columns = 624.
// Vertical rhythm: 24 px rows on a 32 pitch, chip rows on the 20 pitch, 12 px (GroupGap) between groups.
// Declared exceptions: NAME field 195 px (= header name field, phaos rule; its "n / 24"
// counter starts on column 4); the button row's columns 0..2 are kept for error text; sheet buttons
// are 2 columns (132) because they sit on the sheet grid, while the browser footer keeps
// the header's 104 px buttons because it mirrors the frozen header.
inline constexpr int SheetCols = 9, SheetW = 2 * Pad + SheetCols * ChipPitchX - Gap, SheetLabelW = ChipW;
inline constexpr int SheetX = (992 - SheetW) / 2;
inline constexpr int sheetCol(int c) { return SheetX + Pad + c * ChipPitchX; }
inline constexpr int sheetSpan(int n) { return n * ChipPitchX - Gap; }
inline constexpr int SheetLabelX = sheetCol(0), SheetFieldX = sheetCol(1), SheetFieldW = sheetSpan(SheetCols - 1);
inline constexpr int SheetRowPitch = Button + Pad, SheetTopY = Pad + Bar + Pad; // first row under the title bar
inline constexpr int SheetChips = SheetCols - 1, SheetChipRows = 6, SheetNotesH = 40;
inline constexpr Rect sheetTitle(int y) { return {sheetCol(0), y + Pad, sheetSpan(SheetCols), Bar}; } // title bar, full inner width
inline constexpr int sheetTopFor(int h) { return (48 + 568 - h) / 2 / Module * Module; } // centred in the face
// Save sheet groups (GroupGap apart): identity (NAME, AUTHOR) | filing (CATEGORY, FOLDER) |
// description (MOD WHEEL, TAGS 6 chip rows) | NOTES | provenance (BASED ON) | actions.
inline constexpr int SheetGroupPitch = Button + GroupGap;
inline constexpr int SheetBodyH = SheetTopY + 3 * SheetRowPitch + 2 * SheetGroupPitch + (SheetChipRows * Row - Gap + GroupGap) + (SheetNotesH + GroupGap) + SheetGroupPitch + Button + Pad;
inline constexpr int SheetY = sheetTopFor(SheetBodyH);
inline constexpr int SheetNameY = SheetY + SheetTopY, SheetAuthorY = SheetNameY + SheetRowPitch, SheetCategoryY = SheetAuthorY + SheetGroupPitch;
inline constexpr int SheetFolderY = SheetCategoryY + SheetRowPitch, SheetModWheelY = SheetFolderY + SheetGroupPitch, SheetTagsY = SheetModWheelY + SheetRowPitch;
inline constexpr int SheetNotesY = SheetTagsY + SheetChipRows * Row - Gap + GroupGap;
inline constexpr int SheetBasedY = SheetNotesY + SheetNotesH + GroupGap, SheetButtonsY = SheetBasedY + SheetGroupPitch;
inline constexpr int SheetH = SheetButtonsY + Button + Pad - SheetY;
inline constexpr Rect Sheet{SheetX, SheetY, SheetW, SheetH};
static_assert(SheetH == SheetBodyH && SheetH % (2 * Module) == 0 && Sheet.y - 48 == 568 - Sheet.b(), "save sheet centred exactly on grid");
inline constexpr Rect SheetName{SheetFieldX, SheetNameY, HeaderField, Button};
inline constexpr int SheetCounterX = sheetCol(4); // "n / 24" after the NAME field, on the next column
inline constexpr Rect SheetAuthor{SheetFieldX, SheetAuthorY, SheetFieldW, Button};
inline constexpr Rect SheetCategory{SheetFieldX, SheetCategoryY, SheetFieldW, Button};
inline constexpr Rect SheetFolder{SheetFieldX, SheetFolderY, sheetSpan(6), Button};
inline constexpr Rect SheetNewFolder{sheetCol(7), SheetFolderY, sheetSpan(2), Button}; // a 2-column sheet button
inline constexpr Rect SheetModWheel{SheetFieldX, SheetModWheelY, SheetFieldW, Button};
inline constexpr Rect sheetChip(int i) { return {sheetCol(1 + i % SheetChips), SheetTagsY + (i / SheetChips) * ChipPitchY, ChipW, ChipH}; }
// Tags: the whole vocabulary (43), up to 4 custom tags and the "+ custom" slot (or the 2-slot
// entry field) fill 6 rows of 8 exactly, in a fixed order, so chips never move under the cursor.
inline constexpr Rect SheetTagField{sheetChip(SheetChips * SheetChipRows - 2).x, sheetChip(SheetChips * SheetChipRows - 2).y, sheetSpan(2), ChipH}; // size reference
// "+ custom" sits in the slot right after the last tag; the 2-slot entry field starts there,
// or on the next row's first slot when that slot ends a row.
inline constexpr int sheetFieldSlot(int afterLast) { return afterLast % SheetChips == SheetChips - 1 ? afterLast + 1 : afterLast; }
inline constexpr Rect sheetTagField(int afterLast) { return {sheetChip(sheetFieldSlot(afterLast)).x, sheetChip(sheetFieldSlot(afterLast)).y, sheetSpan(2), ChipH}; }
inline constexpr Rect SheetNotes{SheetFieldX, SheetNotesY, SheetFieldW, SheetNotesH};
inline constexpr Rect SheetBased{SheetFieldX, SheetBasedY, SheetFieldW, Button};
inline constexpr Rect sheetButton(int fromRight) { return {sheetCol(SheetCols - 2 - 2 * fromRight), SheetButtonsY, sheetSpan(2), Button}; }
inline constexpr Rect SheetSave = sheetButton(0), SheetExport = sheetButton(1), SheetCancel = sheetButton(2);
inline constexpr Rect SheetError{SheetLabelX, SheetButtonsY, sheetSpan(3), Button}; // left of CANCEL
} // namespace xs::presets::layout
