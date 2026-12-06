// GPL-2.0-or-later. Preset browser and save sheet geometry, in native window pixels
// (992x568, header included). Windows-free so the grid rules can be unit tested.
//
// Declared grid (tech-wiki eurythmy rules): module 4 px; gaps 4 (inside a group) and
// 8 (padding, between controls/regions); buttons and fields 24 high (= header buttons);
// rows 20; chips 64x16 on a 68x20 pitch; section bars 16; paragraph lines 16.
// Type: 11 px content (= header preset font) and 9 px meta/chips/bars.
// Declared exceptions: (1) outer margin 10 px, from the frozen header's right edge
// (982) mirrored on the left; (2) save-sheet NAME field 195 px = header name field;
// (3) the header itself is unchanged.
#pragma once
namespace xs::presets::layout {
struct Rect { int x, y, w, h; constexpr int r() const { return x + w; } constexpr int b() const { return y + h; }
  constexpr bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; } };
inline constexpr int Module = 4, Gap = 4, Pad = 8, Button = 24, Row = 20, Bar = 16, Line = 16;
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
// Top bar
inline constexpr Rect Search{LeftCol.x, TopY, LeftCol.w, Button};
inline constexpr int ScopeW = 72, SortW = 128;
inline constexpr Rect scope(int i) { return {MidCol.x + i * (ScopeW + Gap), TopY, ScopeW, Button}; }
inline constexpr Rect FavouritesOnly{scope(2).r() + Gap, TopY, Button, Button};
inline constexpr Rect SortButton{FavouritesOnly.r() + Pad, TopY, SortW, Button};
inline constexpr int CountX = SortButton.r() + Pad;
inline constexpr Rect Import{ColumnBrowse, TopY, HeaderButtonW, Button};
inline constexpr Rect Folder{ColumnSave, TopY, HeaderButtonW, Button};
// Left column facets: bar, then rows; groups separated by Pad.
inline constexpr int CategoryRows = 11, AuthorRows = 3, PackRows = 3;
inline constexpr int CategoryBarY = LeftCol.y + Pad, CategoryRowY = CategoryBarY + Bar + Gap;
inline constexpr int AuthorBarY = CategoryRowY + CategoryRows * Row + Pad, AuthorRowY = AuthorBarY + Bar + Gap;
inline constexpr int PackBarY = AuthorRowY + AuthorRows * Row + Pad, PackRowY = PackBarY + Bar + Gap;
inline constexpr Rect facetBar(int y) { return {LeftCol.x + Pad, y, LeftCol.w - 2 * Pad, Bar}; }
inline constexpr Rect facetRow(int firstY, int i) { return {LeftCol.x + Gap, firstY + i * Row, LeftCol.w - 2 * Gap, Row}; }
// Tag strip: 8 chips fill the strip's inner width exactly.
inline constexpr int StripChips = 8, StripRows = 2;
inline constexpr Rect TagStrip{MidCol.x, RegionTop, MidCol.w, Pad + StripRows * ChipH + (StripRows - 1) * Gap + Pad};
inline constexpr Rect stripChip(int i) { return {TagStrip.x + Pad + (i % StripChips) * ChipPitchX, TagStrip.y + Pad + (i / StripChips) * ChipPitchY, ChipW, ChipH}; }
// List
inline constexpr Rect List{MidCol.x, TagStrip.b() + Pad, MidCol.w, RegionBottom - (TagStrip.b() + Pad)};
inline constexpr Rect ListHeader{List.x + Gap, List.y + Gap, List.w - 2 * Gap, Row - Gap};
inline constexpr int ListRows = (List.h - Row) / Row;
inline constexpr Rect listRow(int i) { return {List.x + Gap, List.y + Row + i * Row, List.w - 2 * Gap, Row}; }
inline constexpr int ColStar = List.x + 10, ColName = List.x + 24, ColCategory = List.x + 208, ColAuthor = List.x + 312, ColTags = List.x + 412;
inline constexpr Rect starHit(int i) { return {List.x + Gap, listRow(i).y, 20, Row}; }
inline constexpr Rect Scrollbar{List.r() - 8, List.y + Row, 4, List.h - Row - 4};
// Info pane
inline constexpr int InfoX = InfoCol.x + Pad, InfoValueX = InfoX + 80, InfoW = InfoCol.w - 2 * Pad;
inline constexpr int InfoChips = 3; // 3 x 64 + 2 x 4 = 200 = InfoW
inline constexpr Rect InfoStar{InfoCol.r() - Pad - 12, RegionTop + Pad + Bar + Gap + 4, 12, 12};
// Footer mirrors the header
inline constexpr Rect Cancel{ColumnBrowse, FooterY, HeaderButtonW, Button};
inline constexpr Rect Keep{ColumnSave, FooterY, HeaderButtonW, Button};
inline constexpr Rect Mutate{ContentLeft, FooterY, HeaderButtonW, Button}; // left edge = filter column / search box
inline constexpr int FooterHintX = Mutate.r() + Pad;

// ---- Modal sheets (save, MUTATE): one shared grid, centred over the dimmed face ----
// 9 columns of 64 on the 68 chip pitch. Column 0 is the label column (one label per row,
// left aligned); columns 1..8 hold the controls. Every control spans whole columns:
// sheetSpan(n) = n chips + (n - 1) gaps. Single-line fields span 4, chip groups 1 per chip,
// notes/tags/readouts 8, sheet buttons 2. Sheet width = 2 pads + 9 columns = 624.
// Declared exceptions: NAME field 195 px (= header name field, phaos rule); sheet buttons
// are 2 columns (132) because they sit on the sheet grid, while the browser footer keeps
// the header's 104 px buttons because it mirrors the frozen header.
inline constexpr int SheetCols = 9, SheetW = 2 * Pad + SheetCols * ChipPitchX - Gap, SheetLabelW = ChipW;
inline constexpr int SheetX = (992 - SheetW) / 2;
inline constexpr int sheetCol(int c) { return SheetX + Pad + c * ChipPitchX; }
inline constexpr int sheetSpan(int n) { return n * ChipPitchX - Gap; }
inline constexpr int SheetLabelX = sheetCol(0), SheetFieldX = sheetCol(1), SheetFieldW = sheetSpan(SheetCols - 1);
inline constexpr int SheetRowPitch = Button + Pad, SheetTopY = Pad + Bar + Pad; // first row under the title bar
inline constexpr int SheetChips = SheetCols - 1, SheetChipRows = 3, SheetNotesH = 40;
inline constexpr Rect sheetTitle(int y) { return {sheetCol(0), y + Pad, sheetSpan(SheetCols), Bar}; } // title bar, full inner width
inline constexpr int sheetTopFor(int h) { return (48 + 568 - h) / 2 / Module * Module; } // centred in the face
// Save sheet rows: NAME, AUTHOR, CATEGORY, FOLDER, MOD WHEEL, TAGS (3 chip rows), NOTES, BASED ON, buttons.
inline constexpr int SheetBodyH = SheetTopY + 5 * SheetRowPitch + (SheetChipRows * Row - Gap + Pad) + (SheetNotesH + Pad) + (Bar + Pad) + Button + Pad;
inline constexpr int SheetY = sheetTopFor(SheetBodyH);
inline constexpr int SheetNameY = SheetY + SheetTopY, SheetAuthorY = SheetNameY + SheetRowPitch, SheetCategoryY = SheetAuthorY + SheetRowPitch;
inline constexpr int SheetFolderY = SheetCategoryY + SheetRowPitch, SheetModWheelY = SheetFolderY + SheetRowPitch, SheetTagsY = SheetModWheelY + SheetRowPitch;
inline constexpr int SheetNotesY = SheetTagsY + SheetChipRows * Row - Gap + Pad;
inline constexpr int SheetBasedY = SheetNotesY + SheetNotesH + Pad, SheetButtonsY = SheetBasedY + Bar + Pad;
inline constexpr int SheetH = SheetButtonsY + Button + Pad - SheetY;
inline constexpr Rect Sheet{SheetX, SheetY, SheetW, SheetH};
inline constexpr Rect SheetName{SheetFieldX, SheetNameY, HeaderField, Button};
inline constexpr int SheetCounterX = sheetCol(4); // "n / 24" after the NAME field, on the next column
inline constexpr Rect SheetAuthor{SheetFieldX, SheetAuthorY, sheetSpan(4), Button};
inline constexpr Rect SheetCategory{SheetFieldX, SheetCategoryY, sheetSpan(4), Button};
inline constexpr Rect SheetFolder{SheetFieldX, SheetFolderY, sheetSpan(3), Button};
inline constexpr Rect SheetNewFolder{sheetCol(4), SheetFolderY, ChipW, Button};
inline constexpr Rect SheetModWheel{SheetFieldX, SheetModWheelY, sheetSpan(4), Button};
inline constexpr Rect sheetChip(int i) { return {sheetCol(1 + i % SheetChips), SheetTagsY + (i / SheetChips) * ChipPitchY, ChipW, ChipH}; }
// Custom tag entry spans the last two chip slots: 132 x 16.
inline constexpr Rect SheetTagField{sheetChip(SheetChips * SheetChipRows - 2).x, sheetChip(SheetChips * SheetChipRows - 2).y, sheetSpan(2), ChipH};
inline constexpr Rect SheetNotes{SheetFieldX, SheetNotesY, SheetFieldW, SheetNotesH};
inline constexpr Rect sheetButton(int fromRight) { return {sheetCol(SheetCols - 2 - 2 * fromRight), SheetButtonsY, sheetSpan(2), Button}; }
inline constexpr Rect SheetSave = sheetButton(0), SheetExport = sheetButton(1), SheetCancel = sheetButton(2);
inline constexpr Rect SheetError{SheetLabelX, SheetButtonsY, sheetSpan(3), Button}; // left of CANCEL
} // namespace xs::presets::layout
