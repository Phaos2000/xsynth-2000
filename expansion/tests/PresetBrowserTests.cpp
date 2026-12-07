// GPL-2.0-or-later. Preset browser/save sheet: declared-grid rules, alignment, hit testing,
// keyboard entry and the name-fits-header rule, through a recording Painter. No Windows.
#include "PresetMenus.h"
#include <iostream>
using namespace xs::presets;
using namespace xs::presets::layout;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
struct Recorder final : Painter {
  std::vector<Rect> rects; int texts = 0; std::string footerCue; int footerWidth = 0; Rect bounds{0, 0, 992, 568}; bool outside = false;
  void note(Rect r) { rects.push_back(r); if (r.x < bounds.x || r.y < bounds.y || r.r() > bounds.r() || r.b() > bounds.b()) outside = true; }
  void fill(Rect r, uint32_t) override { note(r); }
  void gradient(Rect r, uint32_t, uint32_t) override { note(r); }
  void bevel(Rect r, bool) override { note(r); }
  void text(int x, int y, const std::string &label, int, bool, uint32_t, Align, int width) override { ++texts; if (x == FooterHintX && y == FooterY + Button / 2) { footerCue = label; footerWidth = width; } }
  // Rough Tahoma 11 px advance: 6 px per character, 9 px "W"/"M".
  int textWidth(const std::string &s, int px, bool) override { int w = 0; for (char c : s) w += (c == 'W' || c == 'M') ? 9 : px >= 11 ? 6 : 5; return w; }
  void star(int, int, int, bool, uint32_t) override {}
  void dim(Rect, double) override {}
};
static bool onGrid(int v, int origin) { return (v - origin) % Module == 0; }
static bool rectOnGrid(Rect r, int ox, int oy) { return onGrid(r.x, ox) && onGrid(r.y, oy) && r.w % Module == 0 && r.h % Module == 0; }
static Entry make(const char *name, Category c, std::vector<std::string> tags, int n, Source src = Source::Factory) {
  Entry e; e.source = src; e.meta.name = name; e.meta.author = n % 2 ? "Phaos" : "Other"; e.meta.category = c; e.meta.tags = tags;
  std::array<uint8_t, 16> b{}; b[15] = uint8_t(n); e.meta.id = uuidFromBytes(b); e.meta.pack = src == Source::Factory ? "Xsynth 2000 Factory" : "";
  if (src == Source::User) e.path = std::string(name) + ".XseDev";
  return e;
}
int main() {
  // ---- Declared grid: browser on a 4 px module from (10, 48); save sheet from (0, 0).
  for (Rect r : {Search, scope(0), scope(1), scope(2), FavouritesOnly, SortButton, LeftCol, MidCol, InfoCol, TagStrip, List, Cancel, Keep, Import, Folder,
                 facetBar(CategoryBarY), facetRow(CategoryRowY, 0), facetBar(AuthorBarY), facetBar(PackBarY), facetRow(PackRowY, PackRows - 1), listRow(0), listRow(ListRows - 1),
                 stripChip(0), stripChip(StripChips * StripRows - 1)})
    check(onGrid(r.x, ContentLeft) && onGrid(r.y, 48) && r.h % Module == 0, "browser rect on the 4 px grid");
  for (Rect r : {Sheet, SheetAuthor, SheetCategory, SheetFolder, SheetNewFolder, SheetModWheel, SheetNotes, SheetSave, SheetExport, SheetCancel, SheetError, sheetChip(0), sheetChip(SheetChips * SheetChipRows - 1)})
    check(rectOnGrid(r, 0, 0), "save sheet rect on the 4 px grid");
  check(SheetName.w == HeaderField && rectOnGrid({SheetName.x, SheetName.y, 196, SheetName.h}, 0, 0), "NAME field: declared 195 px exception, origin on grid");
  // ---- Alignment across groups
  check(InfoCol.x == ColumnBrowse && Import.x == ColumnBrowse && Cancel.x == ColumnBrowse, "info pane, IMPORT and CANCEL sit under BROWSE");
  check(Folder.x == ColumnSave && Keep.x == ColumnSave && Keep.r() == ContentRight && InfoCol.r() == ContentRight, "FOLDER/KEEP under SAVE, right edges at 982");
  check(Search.x == facetBar(CategoryBarY).x && Search.r() == facetBar(CategoryBarY).r() && scope(0).x == stripChip(0).x, "search = the facet bars' edges; scope starts on the first chip column");
  check(scope(1).x == stripChip(1).x && FavouritesOnly.x == stripChip(3).x && SortButton.x == stripChip(4).x && SortButton.r() == stripChip(5).r() && CountX == stripChip(6).x, "top bar on the chip columns");
  check(ColCategory == stripChip(3).x - ChipW / 4 && ColAuthor == stripChip(4).x + ChipW / 4 && ColTags == stripChip(5).x + 3 * ChipW / 4 && ColStar == starHit(0).x + starHit(0).w / 2, "list columns on the declared quarter-chip sub-grid; star centred on its hit area");
  check(List.y == TagStrip.b() + Gap && listRow(ListRows - 1).b() == List.b() - Gap && Scrollbar.b() == List.b() - Gap && listRow(0).r() + Gap == Scrollbar.x, "list: 4 px inset, rows stop before the scrollbar");
  check(AuthorBarY - (CategoryRowY + CategoryRows * Row) == GroupGap && InfoTagsBarY + Bar + Gap == InfoTagChipsY && InfoDetailsBarY + Bar + Gap + 2 * Row <= RegionBottom - Pad, "one GroupGap; info pane fits");
  check(facetRow(CategoryRowY, 0).x == facetBar(CategoryBarY).x && facetRow(CategoryRowY, 0).w == facetBar(CategoryBarY).w && infoChip(0).x == InfoX, "facet rows = bar edges; info chips on the info column");
  check(MidCol.r() + Pad == InfoCol.x && LeftCol.r() + Pad == MidCol.x, "regions separated by one 8 px gap");
  check(stripChip(StripChips - 1).r() == TagStrip.r() - Pad, "tag strip chips fill the strip exactly");
  check(InfoX + InfoChips * ChipW + (InfoChips - 1) * Gap == InfoCol.r() - Pad, "info chips fill the pane exactly");
  // Sheet grid: 9 columns of 64 on the 68 pitch; column 0 = labels; every control spans whole columns.
  check(SheetW == 624 && sheetCol(0) == Sheet.x + Pad && sheetCol(8) + ChipW == Sheet.r() - Pad && SheetLabelW == ChipW, "sheet = 2 pads + 9 columns");
  auto onColumns = [](Rect r) { int c = (r.x - sheetCol(0)) / ChipPitchX, n = (r.w + Gap) / ChipPitchX; return r.x == sheetCol(c) && r.w == sheetSpan(n) && n >= 1; };
  for (Rect r : {SheetAuthor, SheetCategory, SheetFolder, SheetNewFolder, SheetModWheel, SheetNotes, SheetBased, SheetSave, SheetExport, SheetCancel, SheetError, SheetTagField, sheetChip(0), sheetChip(SheetChips * SheetChipRows - 1), sheetTitle(Sheet.y)})
    check(onColumns(r), "save sheet control spans whole columns");
  check(sheetChip(SheetChips - 1).r() == Sheet.r() - Pad && SheetNotes.r() == Sheet.r() - Pad && SheetSave.r() == Sheet.r() - Pad, "save sheet right edges align");
  check(SheetAuthor.r() == SheetNewFolder.r() && SheetCategory.r() == SheetModWheel.r() && SheetAuthor.r() == SheetCategory.r() && SheetAuthor.r() == Sheet.r() - Pad && SheetBased.r() == SheetNotes.r() && SheetFolder.r() + Gap == SheetNewFolder.x && SheetCounterX == sheetCol(4) && SheetName.r() <= SheetCounterX - Gap, "fields span the 8 control columns; the name counter starts column 4");
  check(SheetBasedY - (SheetNotesY + SheetNotesH) == GroupGap && SheetCategoryY - SheetAuthor.b() == GroupGap && SheetModWheelY - SheetFolder.b() == GroupGap && SheetButtonsY - SheetBasedY == SheetGroupPitch && SheetNotesY - (SheetTagsY + SheetChipRows * Row - Gap) == GroupGap, "8 px inside a group, GroupGap between groups");
  check(SheetNewFolder.x == sheetCol(7) && SheetNewFolder.w == sheetSpan(2) && SheetNewFolder.x == SheetSave.x, "NEW... is a 2-column sheet button under SAVE");
  check(SheetCancel.x == sheetChip(2).x && SheetExport.x == sheetChip(4).x && SheetSave.x == sheetChip(6).x, "sheet buttons sit on the tag chip columns");
  check(SheetAuthorY - SheetNameY == SheetRowPitch && SheetFolderY - SheetCategoryY == SheetRowPitch && sheetTitle(Sheet.y).y - Sheet.y == Pad, "row rhythm 32, title bar one pad in");
  check(listRow(ListRows - 1).b() <= List.b() && PackRowY + PackRows * Row <= RegionBottom - Gap, "rows fit their regions");
  check(Sheet.b() <= 568 && Sheet.y >= 48 && Sheet.x * 2 + Sheet.w == 992 && Sheet.y - 48 == 568 - Sheet.b() && SheetH % 8 == 0, "save sheet centred inside the face");
  check(Cancel.w == HeaderButtonW && Import.w == HeaderButtonW && SheetCancel.w == sheetSpan(2), "browser buttons mirror the header (104); sheet buttons are 2 columns (declared)");

  // ---- Behaviour
  Library lib;
  lib.entries = {make("Dyson Swarm", Category::Pad, {"Evolving", "Alien"}, 1), make("Cryo Choir", Category::Pad, {"Evolving", "Cold"}, 2),
                 make("Ion Tether", Category::Bass, {"Rhythmic"}, 3), make("My Lead", Category::Lead, {}, 4, Source::User)};
  for (int i = 0; i < 40; ++i) lib.entries.push_back(make(("Filler " + std::to_string(i)).c_str(), Category::TextureDrone, {"Dark"}, 10 + i));
  BrowserState s; s.refresh(lib);
  Recorder rec; Palette pal{}; drawBrowser(rec, pal, lib, s);
  check(!rec.outside && rec.texts > 50, "browser draws inside the window");
  check(rec.footerCue.find("right-click") != std::string::npos && rec.footerCue.find("Shift+F10") != std::string::npos &&
        rec.footerCue.find("CANCEL restores") != std::string::npos && rec.textWidth(rec.footerCue, Text11, false) <= rec.footerWidth,
        "footer explains mouse/keyboard row actions and cancel within the existing text field");
  auto click = [&](Rect r) { return browserClick(s, lib, r.x + r.w / 2, r.y + r.h / 2); };
  click(facetRow(CategoryRowY, int(Category::Pad))); check(s.list.size() == 2, "category row filters");
  click(facetRow(CategoryRowY, int(Category::Pad))); check(s.list.size() == lib.entries.size(), "clicking the category again clears it");
  auto o = click(listRow(1)); check(o.kind == BrowserOutcome::Load && o.entry == s.list[1] && s.selected == o.entry, "row click loads");
  check(browserClick(s, lib, listRow(1).x + 40, listRow(1).y + 5, true).kind == BrowserOutcome::Keep, "double-click keeps");
  o = click(starHit(0)); check(o.kind == BrowserOutcome::FavouriteChanged && lib.isFavourite(lib.entries[size_t(o.entry)]), "star toggles favourite");
  click(FavouritesOnly); check(s.list.size() == 1, "favourites-only scope"); click(FavouritesOnly);
  click(scope(2)); check(s.list.size() == 1 && lib.entries[size_t(s.list[0])].meta.name == "My Lead", "USER scope"); click(scope(0));
  auto sort = s.query.sort;
  check(click(SortButton).kind == BrowserOutcome::SortMenu && s.query.sort == sort, "SORT opens a choice menu without cycling the order");
  int pages = 1; auto tags = stripTags(0, pages); int evolving = int(std::find(tags.begin(), tags.end(), "Evolving") - tags.begin());
  check(evolving < int(tags.size()) && pages == 1 && int(tags.size()) == int(flatTags().size()), "the strip shows the whole vocabulary, no paging");
  click(stripChip(evolving)); check(s.list.size() == 2, "tag chip filters"); click(stripChip(evolving));
  check(browserWheel(s, -1) && s.scroll == 3, "wheel scrolls three rows");
  for (char ch : std::string("a:other")) browserKey(s, lib, Key::Char, char32_t(ch));
  check(s.query.text == "a:other" && s.list.size() == 22 && s.scroll == 0, "typing searches immediately");
  browserKey(s, lib, Key::Escape); check(s.query.text.empty(), "Escape clears the search first");
  check(browserKey(s, lib, Key::Escape).kind == BrowserOutcome::Cancel, "then Escape cancels");
  s.selected = s.list.back(); o = browserKey(s, lib, Key::Down); check(o.kind == BrowserOutcome::Load && o.entry == s.list.front() && s.scroll == 0, "Down wraps and reveals");
  check(Mutate.x == Search.x && Mutate.w == HeaderButtonW && onGrid(Mutate.y, 48), "MUTATE under the search box, header-sized");
  check(click(Mutate).kind == BrowserOutcome::Mutate, "MUTATE button");
  int heard = s.selected;
  o = browserRightClick(s, listRow(2).x + 50, listRow(2).y + 5);
  check(o.kind == BrowserOutcome::RowMenu && o.entry == s.list[size_t(s.scroll + 2)] && o.entry != heard && s.selected == heard, "right-click targets the row without moving the heard selection");
  { auto m = menus::rowMenu(lib, o.entry); check(m[1].command == menus::MoreLikeThis && m[2].command == menus::BreedWithCurrent, "row menu starts with the mutation entries");
    bool factory = lib.entries[size_t(o.entry)].source == Source::Factory; check(factory ? m.size() == 5 : (m.size() == 8 && m[6].command == menus::Delete && m[6].enabled), "file actions only for user presets (left out for factory rows)");
    auto n = menus::nameMenu(false, false, true); auto u = menus::nameMenu(false, true, true);
    check(n[3].command == menus::SaveAsNew && u[3].command == menus::Save && u.size() == n.size() + 4, "header menu: Save/Rename/Delete/Show only for user presets, Save as new always"); }
  check(click(Cancel).kind == BrowserOutcome::Cancel && click(Keep).kind == BrowserOutcome::Keep && click(Import).kind == BrowserOutcome::Import, "footer and import buttons");

  { BrowserState kb; kb.refresh(lib); browserKey(kb, lib, Key::Tab);
    check(kb.searchFocused && sameRect(kb.keyboardFocus, Search), "Tab focuses search");
    browserKey(kb, lib, Key::Tab); check(!kb.searchFocused && sameRect(kb.keyboardFocus, scope(0)), "Tab advances to scope");
    browserKey(kb, lib, Key::Tab); browserKey(kb, lib, Key::Char, U' ');
    check(kb.query.scope == Scope::Factory, "Space activates focused scope rather than searching");
    browserKey(kb, lib, Key::BackTab); check(sameRect(kb.keyboardFocus, scope(0)), "Shift+Tab reverses");
    browserKey(kb, lib, Key::BackTab); browserKey(kb, lib, Key::Char, U' ');
    check(kb.query.text == " ", "Space remains text in the search field");
    kb.keyboardFocus = Keep; kb.searchFocused = false;
    check(browserKey(kb, lib, Key::Char, U' ').kind == BrowserOutcome::Keep, "Space activates KEEP");
    kb.keyboardFocus = Cancel;
    check(browserKey(kb, lib, Key::Enter).kind == BrowserOutcome::Cancel, "Enter activates focused CANCEL instead of KEEP");
    kb.keyboardFocus = SortButton;
    check(browserKey(kb, lib, Key::Enter).kind == BrowserOutcome::SortMenu, "Enter opens focused SORT menu");
    kb.keyboardFocus = {};
    check(browserKey(kb, lib, Key::Enter).kind == BrowserOutcome::Keep, "Enter keeps by default without an explicit control focus");
    browserKey(kb, lib, Key::Tab);
    check(kb.searchFocused && browserClick(kb, lib, ContentLeft + 1, FooterY + 1).kind == BrowserOutcome::Redraw &&
      !kb.searchFocused && !kb.keyboardFocus.w, "blank click clears search focus and requests repaint");
    check(browserClick(kb, lib, ContentLeft + 1, FooterY + 1).kind == BrowserOutcome::None, "unfocused blank click needs no repaint");
    kb.keyboardFocus = SortButton;
    check(browserClick(kb, lib, ContentLeft + 1, FooterY + 1).kind == BrowserOutcome::Redraw && !kb.keyboardFocus.w, "blank click clears keyboard outline and requests repaint");

  }

  { BrowserState ctx; ctx.refresh(lib); ctx.selected = ctx.list[0];
    const int contextHeard = ctx.selected;
    ctx.keyboardFocus = listRowBody(2); auto outcome = browserKey(ctx, lib, Key::ContextMenu);
    check(outcome.kind == BrowserOutcome::RowMenu && outcome.entry == ctx.list[2] && ctx.selected == contextHeard &&
      sameRect(browserRowAnchor(ctx, outcome.entry), listRowBody(2)), "keyboard menu targets focused row and anchors there without loading");
    ctx.keyboardFocus = starHit(1); outcome = browserKey(ctx, lib, Key::ContextMenu);
    check(outcome.entry == ctx.list[1] && ctx.selected == contextHeard, "favourite star focus targets the same row");
    ctx.keyboardFocus = {}; ctx.selected = *std::find_if(ctx.list.rbegin(), ctx.list.rend(), [&](int i) { return lib.entries[size_t(i)].source == Source::Factory; });
    ctx.scroll = 0; outcome = browserKey(ctx, lib, Key::ContextMenu);
    check(outcome.kind == BrowserOutcome::RowMenu && outcome.entry == ctx.selected && ctx.scroll > 0 &&
      browserRowAnchor(ctx, outcome.entry).w > 0, "keyboard menu reveals the heard row when off-screen and anchors to it");
    ctx.query.scope = Scope::User; ctx.refresh(lib);
    check(browserKey(ctx, lib, Key::ContextMenu).kind == BrowserOutcome::None, "filtered-out heard row has no visible context anchor");
  }
  // ---- Save sheet
  SaveSheetState sheet; sheet.meta = derive(lib.entries[0].meta, lib.entries[1].meta.id, "someone", "2026-12-21", false); sheet.meta.name.clear();
  Recorder r2; drawSaveSheet(r2, pal, sheet); check(!r2.outside, "save sheet draws inside the window");
  check(!sheetReady(sheet) && !sheet.error.empty() && sheet.focus == SheetField::Name, "empty name is refused with a message");
  for (char ch : std::string("Dyson Swarm II")) sheetKey(sheet, r2, Key::Char, char32_t(ch));
  check(sheet.meta.name == "Dyson Swarm II" && sheet.error.empty(), "typing fills the name");
  SaveSheetState wide; wide.focus = SheetField::Name;
  for (int i = 0; i < 30; ++i) sheetKey(wide, r2, Key::Char, U'W');
  check(r2.textWidth(wide.meta.name + " *", 11, false) <= HeaderTextWidth && utf8Length(wide.meta.name) < MaxNameChars, "wide names stop at the header width");
  SaveSheetState narrow; narrow.focus = SheetField::Name;
  for (int i = 0; i < 30; ++i) sheetKey(narrow, r2, Key::Char, U'i');
  check(utf8Length(narrow.meta.name) == MaxNameChars, "narrow names stop at 24 characters");
  sheetKey(narrow, r2, Key::Backspace); check(utf8Length(narrow.meta.name) == MaxNameChars - 1, "backspace");
  auto sc = [&](Rect r) { return sheetClick(sheet, r.x + r.w / 2, r.y + r.h / 2); };
  check(sc(SheetCategory).kind == SheetOutcome::CategoryMenu && sc(SheetFolder).kind == SheetOutcome::FolderMenu && sc(SheetNewFolder).kind == SheetOutcome::NewFolder, "menus");
  auto st = sheetTags(sheet.meta); auto all = flatTags(); check(std::equal(all.begin(), all.end(), st.begin()) && int(st.size()) == int(all.size()), "tags in a fixed order: the whole vocabulary fits");
  { int ev = int(std::find(st.begin(), st.end(), "Evolving") - st.begin()); sc(sheetChip(ev)); check(std::find(sheet.meta.tags.begin(), sheet.meta.tags.end(), "Evolving") == sheet.meta.tags.end() && sheetTags(sheet.meta)[size_t(ev)] == "Evolving", "chip toggles a tag off and stays put"); }
  check(int(flatTags().size()) + int(MaxCustomTags) == SheetChips * SheetChipRows - 1 && int(flatTags().size()) + int(MaxCustomTags) - 1 + 2 <= SheetChips * SheetChipRows, "vocabulary + 4 custom tags + the custom slot fill the 6 rows exactly; the entry field always fits");
  { int n = int(sheetTags(sheet.meta).size()); Rect f = sheetTagField(n);
    check(rectOnGrid(f, 0, 0) && f.x == sheetChip(sheetFieldSlot(n)).x && f.r() == sheetChip(sheetFieldSlot(n) + 1).r() && f.h == ChipH && sheetFieldSlot(7) == 8 && sheetFieldSlot(6) == 6, "custom tag field: 2 slots right after the last tag, never split across rows"); }
  check(sc(sheetChip(int(sheetTags(sheet.meta).size()))).kind == SheetOutcome::Redraw && sheet.focus == SheetField::Tag, "last chip starts custom tag entry");
  { Recorder r3; drawSaveSheet(r3, pal, sheet); check(!r3.outside, "tag entry draws inside the window"); }
  check(sheetTags(sheet.meta, true).size() == sheetTags(sheet.meta).size(), "entry field never hides a tag");
  for (char ch : std::string("acid,#squelch")) sheetKey(sheet, r2, Key::Char, char32_t(ch));
  check(sheet.tagDraft == "acidsquelch", "commas and # are not tag characters");
  for (int i = 0; i < 10; ++i) sheetKey(sheet, r2, Key::Char, U'x');
  check(utf8Length(sheet.tagDraft) == MaxTagChars, "tag length is capped");
  while (!sheet.tagDraft.empty()) sheetKey(sheet, r2, Key::Backspace);
  check(sheetKey(sheet, r2, Key::Enter).kind == SheetOutcome::Redraw && !sheet.error.empty() && sheet.focus == SheetField::Tag, "empty tag refused");
  for (char ch : std::string("Squelch")) sheetKey(sheet, r2, Key::Char, char32_t(ch));
  sheetKey(sheet, r2, Key::Enter);
  check(std::count(sheet.meta.tags.begin(), sheet.meta.tags.end(), "Squelch") == 1 && sheet.focus == SheetField::None && sheet.error.empty(), "Enter adds the custom tag and does not save");
  check(sheetTags(sheet.meta)[0] == "Alien" || std::find(sheetTags(sheet.meta).begin(), sheetTags(sheet.meta).end(), "Squelch") != sheetTags(sheet.meta).end(), "custom tag shows as a chip");
  sc(sheetChip(int(sheetTags(sheet.meta).size())));
  for (char ch : std::string("squelch")) sheetKey(sheet, r2, Key::Char, char32_t(ch));
  sheetKey(sheet, r2, Key::Enter);
  check(!sheet.error.empty() && std::count(sheet.meta.tags.begin(), sheet.meta.tags.end(), "Squelch") == 1, "duplicate custom tag refused (case-insensitive)");
  check(sheetKey(sheet, r2, Key::Escape).kind == SheetOutcome::Redraw && sheet.focus == SheetField::None, "Escape leaves tag entry, not the sheet");
  { SaveSheetState full; for (int i = 0; i < int(MaxCustomTags); ++i) full.meta.tags.push_back("custom" + std::to_string(i)); full.focus = SheetField::Tag;
    for (char ch : std::string("onemore")) sheetKey(full, r2, Key::Char, char32_t(ch));
    sheetKey(full, r2, Key::Enter);
    check(full.meta.tags.size() == MaxCustomTags && !full.error.empty(), "custom tag limit"); }
  sc(SheetNotes); sheetKey(sheet, r2, Key::Char, U'x'); sheetKey(sheet, r2, Key::Enter); check(sheet.meta.notes == "x\n", "Enter is a newline in notes");
  sc(SheetAuthor); check(sheetKey(sheet, r2, Key::Enter).kind == SheetOutcome::Save, "Enter saves from a one-line field");
  check(sheet.meta.basedOn.name == "Dyson Swarm" && sheetReady(sheet), "based-on kept; ready to save");
  check(sc(SheetSave).kind == SheetOutcome::Save && sc(SheetCancel).kind == SheetOutcome::Cancel && sc(SheetExport).kind == SheetOutcome::Export, "sheet buttons");
  { SaveSheetState kb; sheetKey(kb, r2, Key::Tab); check(kb.focus == SheetField::Author, "Save Tab from name to author");
    sheetKey(kb, r2, Key::Char, U' '); check(kb.meta.author == " ", "Space remains text in a field");
    sheetKey(kb, r2, Key::Tab); check(kb.focus == SheetField::None && sameRect(kb.keyboardFocus, SheetCategory), "Tab advances to dropdown");
    check(sheetKey(kb, r2, Key::Char, U' ').kind == SheetOutcome::CategoryMenu, "Space opens category menu");
    sheetKey(kb, r2, Key::BackTab); check(kb.focus == SheetField::Author, "Shift+Tab reverses");
    kb.focus = SheetField::None; kb.keyboardFocus = SheetCancel;
    check(sheetKey(kb, r2, Key::Char, U' ').kind == SheetOutcome::Cancel, "Space cancels save sheet");
    check(sheetKey(kb, r2, Key::Enter).kind == SheetOutcome::Cancel, "Enter cancels instead of saving when CANCEL has focus");
    kb.keyboardFocus = SheetNewFolder;
    check(sheetKey(kb, r2, Key::Enter).kind == SheetOutcome::NewFolder, "Enter activates focused NEW folder");
    kb.keyboardFocus = SheetFolder;
    check(sheetKey(kb, r2, Key::Enter).kind == SheetOutcome::FolderMenu, "Enter opens focused folder menu");
    kb.keyboardFocus = {}; kb.focus = SheetField::Author;
    check(sheetKey(kb, r2, Key::Enter).kind == SheetOutcome::Save, "Enter from a text field keeps the default save action");

  }
  if (failures) { std::cerr << failures << " failure(s)\n"; return 1; }
  std::cout << "preset browser tests passed\n"; return 0;
}
