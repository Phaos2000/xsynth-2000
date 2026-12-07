// GPL-2.0-or-later. Preset browser overlay and save sheet: state, drawing through an
// abstract Painter, hit testing and keyboard text entry. Windows-free; the editor supplies
// a Painter backed by its own themed GDI helpers. Geometry: PresetBrowserLayout.h.
#pragma once
#include "PresetBrowserLayout.h"
#include "PresetLibrary.h"
#include "PresetPainter.h"
#include "BrowserWidgets.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace xs::presets {
using layout::Rect;
// ======================= Browser =======================
struct BrowserState {
  Query query;
  bool searchFocused = false;
  Rect keyboardFocus{};
  int scroll = 0;          // first visible row
  int selected = -1;       // entry index (the preset currently heard)
  int tagPage = 0;         // which page of curated tags the strip shows
  std::string error;       // transactional CANCEL failure; footer stays visible for retry
  std::vector<int> list;   // cached results(query); refresh() after any query change
  void refresh(const Library &lib) {
    list = lib.results(query);
    int maxScroll = std::max(0, int(list.size()) - layout::ListRows); scroll = std::clamp(scroll, 0, maxScroll);
  }
  // Keeps the selected row visible (after arrows or a list change).
  void reveal() {
    auto at = std::find(list.begin(), list.end(), selected); if (at == list.end()) return;
    int i = int(at - list.begin());
    if (i < scroll) scroll = i; else if (i >= scroll + layout::ListRows) scroll = i - layout::ListRows + 1;
  }
};
inline std::vector<std::string> flatTags() { std::vector<std::string> all; for (auto &g : curatedTags()) for (auto *t : g.tags) all.push_back(t); return all; }
inline constexpr int StripSlots = layout::StripChips * layout::StripRows; // last slot is "+ N more" when needed
inline const char *SortNames[] = {"SORT: NAME", "SORT: CATEGORY", "SORT: AUTHOR", "SORT: NEWEST", "SORT: RECENT"};
// The facet rows shown for authors/packs: selected first, then by count, at most `rows`.
inline std::vector<std::pair<std::string, int>> facetRows(const std::map<std::string, int> &counts, const std::set<std::string> &selected, int rows) {
  std::vector<std::pair<std::string, int>> all(counts.begin(), counts.end());
  for (auto &s : selected) if (!counts.count(s)) all.push_back({s, 0});
  std::stable_sort(all.begin(), all.end(), [&](auto &a, auto &b) {
    bool sa = selected.count(a.first), sb = selected.count(b.first); if (sa != sb) return sa; return a.second > b.second; });
  if (int(all.size()) > rows) all.resize(size_t(rows));
  return all;
}
inline std::vector<std::string> stripTags(int page, int &pages) {
  auto all = flatTags(); int per = StripSlots - 1; pages = (int(all.size()) + per - 1) / per;
  page = ((page % pages) + pages) % pages; std::vector<std::string> out;
  for (int i = page * per; i < std::min(int(all.size()), (page + 1) * per); ++i) out.push_back(all[size_t(i)]);
  return out;
}

// Rect-based traversal uses the exact hit regions already shared by paint and pointer input.
inline Rect nextFocus(const std::vector<Rect> &stops, Rect prior, bool reverse) {
  if (stops.empty()) return {};
  auto at = std::find_if(stops.begin(), stops.end(), [&](Rect r) { return sameRect(r, prior); });
  int n = int(stops.size());
  return stops[size_t(at == stops.end() ? (reverse ? n - 1 : 0) : (int(at - stops.begin()) + n + (reverse ? -1 : 1)) % n)];
}
inline std::vector<Rect> browserStops(const Library &lib, const BrowserState &s) {
  using namespace layout;
  std::vector<Rect> out{Search, scope(0), scope(1), scope(2), FavouritesOnly, SortButton, Import, Folder};
  for (int i = 0; i < CategoryRows; ++i) out.push_back(facetRow(CategoryRowY, i));
  int authors = int(facetRows(lib.authorCounts(s.query), s.query.authors, AuthorRows).size());
  int packs = int(facetRows(lib.packCounts(s.query), s.query.packs, PackRows).size());
  for (int i = 0; i < authors; ++i) out.push_back(facetRow(AuthorRowY, i));
  for (int i = 0; i < packs; ++i) out.push_back(facetRow(PackRowY, i));
  int pages = 1; auto tags = stripTags(s.tagPage, pages);
  for (int i = 0; i < int(tags.size()); ++i) out.push_back(stripChip(i));
  if (pages > 1) out.push_back(stripChip(StripSlots - 1));
  for (int i = 0; i < ListRows && s.scroll + i < int(s.list.size()); ++i) { out.push_back(starHit(i)); out.push_back(listRowBody(i)); }
  if (s.selected >= 0 && s.selected < int(lib.entries.size())) {
    out.push_back(InfoStar);
    int n = std::min<int>(int(lib.entries[size_t(s.selected)].meta.tags.size()), 2 * InfoChips);
    for (int i = 0; i < n; ++i) out.push_back(infoChip(i));
  }
  out.insert(out.end(), {Mutate, Cancel, Keep}); return out;
}

inline void drawBrowser(Painter &p, const Palette &c, const Library &lib, const BrowserState &s) {
  using namespace layout;
  region(p, c, Overlay);
  // Top bar
  textField(p, c, Search, s.query.text, "Search  (a:author  #tag)", s.searchFocused);
  const char *scopes[] = {"ALL", "FACTORY", "USER"};
  for (int i = 0; i < 3; ++i) button(p, c, scope(i), scopes[i], int(s.query.scope) == i);
  button(p, c, FavouritesOnly, "", s.query.favouritesOnly); p.star(FavouritesOnly.x + FavouritesOnly.w / 2, FavouritesOnly.y + Button / 2, 6, s.query.favouritesOnly, c.star);
  dropdown(p, c, SortButton, SortNames[int(s.query.sort)]);
  readout(p, c, {CountX, TopY, 2 * ChipPitchX - Gap, Button}, std::to_string(s.list.size()) + " / " + std::to_string(lib.entries.size()) + " presets");
  button(p, c, Import, "IMPORT..."); button(p, c, Folder, "FOLDER...");
  // Left column facets
  region(p, c, LeftCol);
  auto row = [&](Rect r, const std::string &label, int count, bool on) { widgets::facetRow(p, c, r, label, count, on); };
  sectionBar(p, c, facetBar(CategoryBarY), "CATEGORY");
  auto cc = lib.categoryCounts(s.query);
  for (int i = 0; i < CategoryRows; ++i) row(facetRow(CategoryRowY, i), CategoryNames[i], cc[size_t(i)], s.query.category == i);
  sectionBar(p, c, facetBar(AuthorBarY), "AUTHOR");
  auto authors = facetRows(lib.authorCounts(s.query), s.query.authors, AuthorRows);
  for (int i = 0; i < int(authors.size()); ++i) row(facetRow(AuthorRowY, i), authors[size_t(i)].first, authors[size_t(i)].second, s.query.authors.count(authors[size_t(i)].first) > 0);
  sectionBar(p, c, facetBar(PackBarY), "PACK");
  auto packs = facetRows(lib.packCounts(s.query), s.query.packs, PackRows);
  for (int i = 0; i < int(packs.size()); ++i) row(facetRow(PackRowY, i), packs[size_t(i)].first, packs[size_t(i)].second, s.query.packs.count(packs[size_t(i)].first) > 0);
  // Tag strip
  region(p, c, TagStrip);
  int pages = 1; auto tags = stripTags(s.tagPage, pages);
  for (int i = 0; i < int(tags.size()); ++i) {
    bool on = std::any_of(s.query.tags.begin(), s.query.tags.end(), [&](const std::string &t) { return lower(t) == lower(tags[size_t(i)]); });
    chip(p, c, stripChip(i), tags[size_t(i)], on);
  }
  if (pages > 1) dropdown(p, c, stripChip(StripSlots - 1), "PAGE " + std::to_string(s.tagPage % pages + 1) + "/" + std::to_string(pages)); // cycles, like every setting dropdown
  // List
  well(p, c, List);
  widgets::listHeader(p, c, ListHeader, {{ColName, "NAME"}, {ColCategory, "CATEGORY"}, {ColAuthor, "AUTHOR"}, {ColTags, "TAGS"}}, ColStar);
  for (int i = 0; i < ListRows && s.scroll + i < int(s.list.size()); ++i) {
    int index = s.list[size_t(s.scroll + i)]; const auto &e = lib.entries[size_t(index)]; auto r = listRow(i); int cy = r.y + r.h / 2;
    bool sel = index == s.selected;
    widgets::listRowBackground(p, c, r, sel, s.scroll + i);
    p.star(ColStar, cy, 4, lib.isFavourite(e), lib.isFavourite(e) ? c.star : c.dim);
    p.textOnBaseline(ColName, cy, e.meta.name, Text11, false, sel ? c.readout : c.text, Align::Left, ColCategory - ColName - Pad);
    p.textOnBaseline(ColCategory, cy, CategoryNames[int(e.meta.category)], Text11, false, c.dim, Align::Left, ColAuthor - ColCategory - Pad);
    p.textOnBaseline(ColAuthor, cy, e.meta.author, Text11, false, c.dim, Align::Left, ColTags - ColAuthor - Pad);
    std::string t; for (auto &x : e.meta.tags) t += (t.empty() ? "" : ", ") + x;
    p.textOnBaseline(ColTags, cy, t, Text9, false, c.dim, Align::Left, r.r() - Pad - ColTags);
  }
  widgets::drawScroll(p, c, Scrollbar, s.scroll, ListRows, int(s.list.size()), Row);
  // Info pane
  region(p, c, InfoCol);
  int y = RegionTop + Pad; sectionBar(p, c, {InfoX, y, InfoW, Bar}, "PRESET"); y += Bar + Gap;
  if (s.selected >= 0 && s.selected < int(lib.entries.size())) {
    const auto &e = lib.entries[size_t(s.selected)]; const auto &m = e.meta;
    p.text(InfoX, y + Row / 2, m.name, Text11, true, 0xFFFFFF, Align::Left, InfoW - 20);
    p.star(InfoStar.x + 6, InfoStar.y + 6, 6, lib.isFavourite(e), lib.isFavourite(e) ? c.star : c.dim); y += Row;
    p.text(InfoX, y + Line / 2, (m.author.empty() ? std::string("Unknown author") : m.author) + "  /  " + CategoryNames[int(m.category)] + "  /  " + e.pack(), Text9, false, c.dim, Align::Left, InfoW);
    y += Line + Gap;
    // Notes: greedy word wrap into at most InfoNoteLines paragraph lines.
    std::vector<std::string> lines; std::string cur, word;
    auto flushWord = [&] {
      if (word.empty()) return;
      std::string trial = cur.empty() ? word : cur + " " + word;
      if (p.textWidth(trial, Text11, false) <= InfoW || cur.empty()) cur = trial;
      else { lines.push_back(cur); cur = word; }
      word.clear();
    };
    for (char ch : m.notes) { if (ch == ' ' || ch == '\n') { flushWord(); if (ch == '\n' && !cur.empty()) { lines.push_back(cur); cur.clear(); } } else word += ch; }
    flushWord(); if (!cur.empty()) lines.push_back(cur);
    if (lines.empty()) p.text(InfoX, y + Line / 2, "No notes", Text11, false, c.dim, Align::Left, InfoW);
    for (int i = 0; i < InfoNoteLines && i < int(lines.size()); ++i) p.text(InfoX, y + i * Line + Line / 2, lines[size_t(i)], Text11, false, c.text, Align::Left, InfoW);
    sectionBar(p, c, {InfoX, InfoTagsBarY, InfoW, Bar}, "TAGS");
    for (int i = 0; i < std::min<int>(int(m.tags.size()), 2 * InfoChips); ++i)
      chip(p, c, infoChip(i), m.tags[size_t(i)], std::any_of(s.query.tags.begin(), s.query.tags.end(), [&](const std::string &t) { return lower(t) == lower(m.tags[size_t(i)]); })); // click = filter by this tag, like the strip
    // Label column = the first chip column (11 px caps, dim, like the sheets' labels); values from the second.
    auto kv = [&](int &ky, const char *k, const std::string &v) { p.text(InfoX, ky + Row / 2, k, Text11, false, c.dim, Align::Left); p.text(InfoValueX, ky + Row / 2, v.empty() ? "-" : v, Text11, false, c.text, Align::Left, InfoCol.r() - Pad - InfoValueX); ky += Row; };
    int ky = InfoPerformanceBarY; sectionBar(p, c, {InfoX, ky, InfoW, Bar}, "PERFORMANCE"); ky += Bar + Gap;
    kv(ky, "MOD WHEEL", m.hints.modWheel); kv(ky, "PRESSURE", m.hints.aftertouch); kv(ky, "VELOCITY", m.hints.velocity);
    ky = InfoDetailsBarY; sectionBar(p, c, {InfoX, ky, InfoW, Bar}, "DETAILS"); ky += Bar + Gap;
    kv(ky, "CREATED", m.created); kv(ky, "BASED ON", m.basedOn.empty() ? "" : m.basedOn.name + " by " + m.basedOn.author);
  } else p.text(InfoX, y + Row / 2, "No preset selected", Text11, false, c.dim, Align::Left);
  // Footer
  button(p, c, Mutate, "MUTATE...");
  p.text(FooterHintX, FooterY + Button / 2, s.error.empty() ? "Click to hear; right-click or Shift+F10 for actions. CANCEL restores the previous sound." : s.error, Text11, false, s.error.empty() ? c.dim : c.star, Align::Left, ColumnBrowse - Pad - FooterHintX);
  button(p, c, Cancel, "CANCEL"); primaryButton(p, c, Keep, "KEEP");
  if (s.keyboardFocus.w && !s.searchFocused) { auto stops = browserStops(lib, s); if (std::any_of(stops.begin(), stops.end(), [&](Rect r) { return sameRect(r, s.keyboardFocus); })) focusOutline(p, c, s.keyboardFocus); }
}

// What a click or key in the browser asks the editor to do.
struct BrowserOutcome { enum Kind { None, Redraw, Load, Cancel, Keep, Import, Folder, FavouriteChanged, Mutate, RowMenu, SortMenu } kind = None; int entry = -1; };

inline BrowserOutcome browserClick(BrowserState &s, Library &lib, int x, int y, bool doubleClick = false) {
  using namespace layout; BrowserOutcome redraw{BrowserOutcome::Redraw};
  bool focusChanged = s.keyboardFocus.w || s.searchFocused;
  s.keyboardFocus = {}; s.searchFocused = Search.contains(x, y);
  if (s.searchFocused) return redraw;
  for (int i = 0; i < 3; ++i) if (scope(i).contains(x, y)) { s.query.scope = Scope(i); s.refresh(lib); return redraw; }
  if (FavouritesOnly.contains(x, y)) { s.query.favouritesOnly = !s.query.favouritesOnly; s.refresh(lib); return redraw; }
  if (SortButton.contains(x, y)) return {BrowserOutcome::SortMenu};
  if (Import.contains(x, y)) return {BrowserOutcome::Import};
  if (Folder.contains(x, y)) return {BrowserOutcome::Folder};
  if (Cancel.contains(x, y)) return {BrowserOutcome::Cancel};
  if (Keep.contains(x, y)) return {BrowserOutcome::Keep};
  if (Mutate.contains(x, y)) return {BrowserOutcome::Mutate, s.selected};
  for (int i = 0; i < CategoryRows; ++i) if (facetRow(CategoryRowY, i).contains(x, y)) { s.query.category = s.query.category == i ? -1 : i; s.refresh(lib); return redraw; }
  auto toggle = [&](std::set<std::string> &set, const std::string &v) { if (!set.erase(v)) set.insert(v); s.refresh(lib); return redraw; };
  auto authors = facetRows(lib.authorCounts(s.query), s.query.authors, AuthorRows);
  for (int i = 0; i < int(authors.size()); ++i) if (facetRow(AuthorRowY, i).contains(x, y)) return toggle(s.query.authors, authors[size_t(i)].first);
  auto packs = facetRows(lib.packCounts(s.query), s.query.packs, PackRows);
  for (int i = 0; i < int(packs.size()); ++i) if (facetRow(PackRowY, i).contains(x, y)) return toggle(s.query.packs, packs[size_t(i)].first);
  int pages = 1; auto tags = stripTags(s.tagPage, pages);
  if (pages > 1 && stripChip(StripSlots - 1).contains(x, y)) { s.tagPage = (s.tagPage + 1) % pages; return redraw; }
  for (int i = 0; i < int(tags.size()); ++i) if (stripChip(i).contains(x, y)) {
    auto &set = s.query.tags; auto t = tags[size_t(i)];
    auto hit = std::find_if(set.begin(), set.end(), [&](const std::string &v) { return lower(v) == lower(t); });
    if (hit != set.end()) set.erase(hit); else set.insert(t);
    s.refresh(lib); return redraw;
  }
  for (int i = 0; i < ListRows && s.scroll + i < int(s.list.size()); ++i) {
    int index = s.list[size_t(s.scroll + i)];
    if (starHit(i).contains(x, y)) { lib.setFavourite(lib.entries[size_t(index)], !lib.isFavourite(lib.entries[size_t(index)])); s.refresh(lib); return {BrowserOutcome::FavouriteChanged, index}; }
    if (listRow(i).contains(x, y)) { s.selected = index; return {doubleClick ? BrowserOutcome::Keep : BrowserOutcome::Load, index}; }
  }
  if (s.selected >= 0 && s.selected < int(lib.entries.size())) { // info-pane tag chips filter by that tag, like the strip
    const auto &info = lib.entries[size_t(s.selected)].meta.tags;
    for (int i = 0; i < std::min<int>(int(info.size()), 2 * InfoChips); ++i) if (infoChip(i).contains(x, y)) {
      auto &q = s.query.tags; auto it = std::find_if(q.begin(), q.end(), [&](const std::string &t) { return lower(t) == lower(info[size_t(i)]); });
      if (it == q.end()) q.insert(info[size_t(i)]); else q.erase(it);
      s.refresh(lib); return redraw;
    }
  }
  if (InfoStar.contains(x, y) && s.selected >= 0) { auto &e = lib.entries[size_t(s.selected)]; lib.setFavourite(e, !lib.isFavourite(e)); s.refresh(lib); return {BrowserOutcome::FavouriteChanged, s.selected}; }
  return focusChanged ? redraw : BrowserOutcome{};
}
// A row menu targets the clicked entry without changing the preset being heard.
inline BrowserOutcome browserRightClick(const BrowserState &s, int x, int y) {
  for (int i = 0; i < layout::ListRows && s.scroll + i < int(s.list.size()); ++i)
    if (layout::listRow(i).contains(x, y)) return {BrowserOutcome::RowMenu, s.list[size_t(s.scroll + i)]};
  return {};
}
inline bool browserWheel(BrowserState &s, int notches) {
  int before = s.scroll; int maxScroll = std::max(0, int(s.list.size()) - layout::ListRows);
  s.scroll = std::clamp(s.scroll - notches * 3, 0, maxScroll); return s.scroll != before;
}
// Keys: printable characters type into the search box (focused or not); Backspace edits;
// Up/Down move the selection and load it; Enter keeps; Escape cancels.
enum class Key { Char, Backspace, Up, Down, Enter, Escape, Tab, BackTab, Left, Right, ContextMenu };
inline Rect browserRowAnchor(const BrowserState &s, int entry) {
  auto at = std::find(s.list.begin(), s.list.end(), entry);
  if (at == s.list.end()) return {};
  int row = int(at - s.list.begin()) - s.scroll;
  return row >= 0 && row < layout::ListRows ? layout::listRowBody(row) : Rect{};
}
inline BrowserOutcome browserContextKey(BrowserState &s) {
  using namespace layout;
  // A keyboard-focused list row (including its favourite star) takes precedence.
  // A context menu must not audition or adopt that entry as the heard selection.
  for (int i = 0; i < ListRows && s.scroll + i < int(s.list.size()); ++i)
    if (sameRect(s.keyboardFocus, starHit(i)) || sameRect(s.keyboardFocus, listRowBody(i)))
      return {BrowserOutcome::RowMenu, s.list[size_t(s.scroll + i)]};
  // Otherwise target the heard entry if it belongs to the current filtered results.
  if (std::find(s.list.begin(), s.list.end(), s.selected) == s.list.end()) return {};
  s.reveal();
  return {BrowserOutcome::RowMenu, s.selected};
}
inline BrowserOutcome browserKey(BrowserState &s, Library &lib, Key k, char32_t ch = 0) {
  BrowserOutcome redraw{BrowserOutcome::Redraw};
  if (k == Key::ContextMenu) return browserContextKey(s);
  if (k == Key::Tab || k == Key::BackTab) {
    Rect prior = s.keyboardFocus.w ? s.keyboardFocus : s.searchFocused ? layout::Search : Rect{};
    s.keyboardFocus = nextFocus(browserStops(lib, s), prior, k == Key::BackTab);
    s.searchFocused = sameRect(s.keyboardFocus, layout::Search); return redraw;
  }
  if ((k == Key::Enter || (k == Key::Char && ch == U' ')) && s.keyboardFocus.w && !s.searchFocused) {
    Rect r = s.keyboardFocus; auto stops = browserStops(lib, s);
    if (std::none_of(stops.begin(), stops.end(), [&](Rect x) { return sameRect(x, r); })) { s.keyboardFocus = {}; return redraw; }
    auto action = browserClick(s, lib, r.x + r.w / 2, r.y + r.h / 2); s.keyboardFocus = r; return action;
  }
  switch (k) {
  case Key::Char: if (ch < 0x20) return {}; if (utf8Length(s.query.text) >= 64) return {}; appendCodePoint(s.query.text, ch); s.searchFocused = true; s.keyboardFocus = layout::Search; s.scroll = 0; s.refresh(lib); return redraw;
  case Key::Backspace: if (s.query.text.empty()) return {}; popCodePoint(s.query.text); s.refresh(lib); return redraw;
  case Key::Up: case Key::Down: { int next = step(s.list, s.selected, k == Key::Down ? 1 : -1); if (next < 0) return {}; s.selected = next; s.reveal(); return {BrowserOutcome::Load, next}; }
  case Key::Enter: return {BrowserOutcome::Keep};
  case Key::Escape: if (s.searchFocused && !s.query.text.empty()) { s.query.text.clear(); s.refresh(lib); return redraw; } return {BrowserOutcome::Cancel};
  default: return {};
  }
  return {};
}

// ======================= Save sheet =======================
enum class SheetField { None, Name, Author, ModWheel, Notes, Tag };
struct SaveSheetState {
  Meta meta;                        // being edited (from derive())
  std::vector<std::string> folders; // "" = library root, else relative subfolder
  int folder = 0;
  SheetField focus = SheetField::Name;
  Rect keyboardFocus{};
  bool canOverwrite = false;        // the loaded preset is the user's own file
  std::string error;                // shown above the buttons, e.g. "Name is required"
  std::string tagDraft;             // custom tag being typed (focus == Tag)
};
// Name rule: <= 24 characters and the name plus " *" fits the header name field at 100%.
inline bool nameFits(Painter &p, const std::string &name) {
  return utf8Length(name) <= MaxNameChars && p.textWidth(name + " *", layout::Text11, false) <= layout::HeaderTextWidth;
}
inline size_t customTags(const Meta &m) { return size_t(std::count_if(m.tags.begin(), m.tags.end(), [](const std::string &x) { return !isCurated(x); })); }
inline std::vector<std::string> sheetTags(const Meta &m, bool editingTag = false) {
  auto all = flatTags(); std::vector<std::string> out;
  int curatedSlots = layout::SheetChips * layout::SheetChipRows - 1; // last slot: "+ custom"
  if (editingTag) --curatedSlots;                                      // the entry field covers one more slot
  // Fixed order (chips never move under the cursor): the vocabulary, then the custom tags.
  for (auto &t : all) if (int(out.size()) < curatedSlots) out.push_back(t);
  for (auto &t : m.tags) if (int(out.size()) < curatedSlots && std::none_of(out.begin(), out.end(), [&](const std::string &x) { return lower(x) == lower(t); })) out.push_back(t);
  return out;
}
inline std::vector<Rect> sheetStops(const SaveSheetState &s) {
  using namespace layout;
  std::vector<Rect> out{SheetName, SheetAuthor, SheetCategory, SheetFolder, SheetNewFolder, SheetModWheel};
  auto tags = sheetTags(s.meta, s.focus == SheetField::Tag);
  for (int i = 0; i < int(tags.size()); ++i) out.push_back(sheetChip(i));
  if (s.focus == SheetField::Tag) out.push_back(sheetTagField(int(tags.size())));
  else if (customTags(s.meta) < MaxCustomTags) out.push_back(sheetChip(int(tags.size())));
  out.insert(out.end(), {SheetNotes, SheetCancel, SheetExport, SheetSave}); return out;
}
inline Rect sheetTextRect(const SaveSheetState &s) {
  using namespace layout;
  switch (s.focus) {
  case SheetField::Name: return SheetName; case SheetField::Author: return SheetAuthor;
  case SheetField::ModWheel: return SheetModWheel; case SheetField::Notes: return SheetNotes;
  case SheetField::Tag: return sheetTagField(int(sheetTags(s.meta, true).size())); default: return {};
  }
}
inline void drawSaveSheet(Painter &p, const Palette &c, const SaveSheetState &s) {
  using namespace layout;
  p.dim({0, 0, 992, 568}, 0.55);
  region(p, c, Sheet); sectionBar(p, c, sheetTitle(Sheet.y), "SAVE PRESET");
  auto label = [&](int x, Rect f, const char *t) { p.text(x, f.y + f.h / 2, t, Text11, false, c.dim, Align::Left); };
  label(SheetLabelX, SheetName, "NAME"); textField(p, c, SheetName, s.meta.name, "", s.focus == SheetField::Name);
  p.textOnBaseline(SheetCounterX, SheetName.y + Button / 2, std::to_string(utf8Length(s.meta.name)) + " / " + std::to_string(MaxNameChars), Text9, false, c.dim, Align::Left);
  label(SheetLabelX, SheetAuthor, "AUTHOR"); textField(p, c, SheetAuthor, s.meta.author, "", s.focus == SheetField::Author);
  label(SheetLabelX, SheetCategory, "CATEGORY"); dropdown(p, c, SheetCategory, CategoryNames[int(s.meta.category)]);
  label(SheetLabelX, SheetFolder, "FOLDER");
  dropdown(p, c, SheetFolder, s.folder > 0 && s.folder < int(s.folders.size()) ? s.folders[size_t(s.folder)] : std::string(UserPack));
  button(p, c, SheetNewFolder, "NEW...");
  label(SheetLabelX, SheetModWheel, "MOD WHEEL"); textField(p, c, SheetModWheel, s.meta.hints.modWheel, "", s.focus == SheetField::ModWheel);
  p.textOnBaseline(SheetLabelX, SheetTagsY + ChipH / 2, "TAGS", Text11, false, c.dim, Align::Left, SheetLabelW, Text9);
  bool editing = s.focus == SheetField::Tag;
  auto tags = sheetTags(s.meta, editing);
  for (int i = 0; i < int(tags.size()); ++i)
    chip(p, c, sheetChip(i), tags[size_t(i)], std::any_of(s.meta.tags.begin(), s.meta.tags.end(), [&](const std::string &t) { return lower(t) == lower(tags[size_t(i)]); }));
  if (editing) { // chip-height entry field, 9 px type like the chips; focus = the same 1 px outline as every field
    const Rect field = sheetTagField(int(tags.size())); well(p, c, field); outline(p, field, c.accent);
    bool empty = s.tagDraft.empty();
    p.text(field.x + Pad, field.y + ChipH / 2, empty ? std::string("new tag, Enter") : s.tagDraft, Text9, false, empty ? c.dim : c.text, Align::Left, field.w - 2 * Pad);
    int caretX = field.x + Pad + (empty ? 0 : p.textWidth(s.tagDraft, Text9, false) + 1); // the same 1 px caret bar as every field
    p.fill({caretX, field.y + 3, 1, ChipH - 6}, c.readout);
  } else if (customTags(s.meta) < MaxCustomTags) chipButton(p, c, sheetChip(int(tags.size())), "+ custom");
  p.text(SheetLabelX, SheetNotes.y + Button / 2, "NOTES", Text11, false, c.dim, Align::Left);
  well(p, c, SheetNotes);
  { // two visible lines, wrapped by width
    std::vector<std::string> lines(1); std::string word;
    auto flush = [&] {
      if (word.empty()) return;
      auto trial = lines.back().empty() ? word : lines.back() + " " + word;
      if (p.textWidth(trial, Text11, false) <= SheetNotes.w - 2 * Pad || lines.back().empty()) lines.back() = trial;
      else lines.push_back(word);
      word.clear();
    };
    for (char ch : s.meta.notes) { if (ch == ' ') flush(); else if (ch == '\n') { flush(); lines.emplace_back(); } else word += ch; }
    flush();
    int first = std::max(0, int(lines.size()) - 2);
    for (int i = 0; i < 2 && first + i < int(lines.size()); ++i) p.text(SheetNotes.x + Pad, SheetNotes.y + 4 + Line / 2 + i * Line, lines[size_t(first + i)], Text11, false, c.text, Align::Left, SheetNotes.w - 2 * Pad);
    if (s.focus == SheetField::Notes) outline(p, SheetNotes, c.accent);
  }
  label(SheetLabelX, SheetBased, "BASED ON");
  readout(p, c, SheetBased, s.meta.basedOn.empty() ? std::string("-") : s.meta.basedOn.name + " by " + s.meta.basedOn.author + " (kept automatically)", s.meta.basedOn.empty());
  if (!s.error.empty()) p.text(SheetError.x, SheetError.y + Button / 2, s.error, Text11, false, c.star, Align::Left, SheetError.w);
  button(p, c, SheetCancel, "CANCEL"); button(p, c, SheetExport, "EXPORT FILE..."); primaryButton(p, c, SheetSave, s.canOverwrite ? "SAVE" : "SAVE NEW");
  if (s.focus == SheetField::None) { auto stops = sheetStops(s); if (std::any_of(stops.begin(), stops.end(), [&](Rect r) { return sameRect(r, s.keyboardFocus); })) focusOutline(p, c, s.keyboardFocus); }
}

struct SheetOutcome { enum Kind { None, Redraw, Cancel, Save, Export, CategoryMenu, FolderMenu, NewFolder, CustomTag } kind = None; };
inline SheetOutcome sheetClick(SaveSheetState &s, int x, int y) {
  using namespace layout; SheetOutcome redraw{SheetOutcome::Redraw};
  if (!Sheet.contains(x, y)) return {};
  s.keyboardFocus = {};
  if (SheetName.contains(x, y)) { s.focus = SheetField::Name; return redraw; }
  if (SheetAuthor.contains(x, y)) { s.focus = SheetField::Author; return redraw; }
  if (SheetModWheel.contains(x, y)) { s.focus = SheetField::ModWheel; return redraw; }
  if (SheetNotes.contains(x, y)) { s.focus = SheetField::Notes; return redraw; }
  if (SheetCategory.contains(x, y)) return {SheetOutcome::CategoryMenu};
  if (SheetFolder.contains(x, y)) return {SheetOutcome::FolderMenu};
  if (SheetNewFolder.contains(x, y)) return {SheetOutcome::NewFolder};
  if (SheetCancel.contains(x, y)) return {SheetOutcome::Cancel};
  if (SheetExport.contains(x, y)) return {SheetOutcome::Export};
  if (SheetSave.contains(x, y)) return {SheetOutcome::Save};
  const int tagCount = int(sheetTags(s.meta, s.focus == SheetField::Tag).size());
  if (s.focus == SheetField::Tag && sheetTagField(tagCount).contains(x, y)) return {};
  if (s.focus != SheetField::Tag && customTags(s.meta) < MaxCustomTags && sheetChip(tagCount).contains(x, y)) { s.focus = SheetField::Tag; s.tagDraft.clear(); return redraw; }
  auto tags = sheetTags(s.meta, s.focus == SheetField::Tag);
  for (int i = 0; i < int(tags.size()); ++i) if (sheetChip(i).contains(x, y)) {
    auto &mt = s.meta.tags; auto hit = std::find_if(mt.begin(), mt.end(), [&](const std::string &t) { return lower(t) == lower(tags[size_t(i)]); });
    if (hit != mt.end()) mt.erase(hit); else mt.push_back(tags[size_t(i)]);
    return redraw;
  }
  s.focus = SheetField::None; return redraw;
}
// Typing into the focused field. The name refuses characters that break the 24-character
// or header-fit rule, so whatever is typed here always fits the header.
// Adds the typed custom tag. False (with s.error) when empty, a duplicate or over the limit.
inline bool commitTag(SaveSheetState &s) {
  auto t = canonicalTag(clean(s.tagDraft, MaxTagChars));
  if (t.empty()) { s.error = "Type a tag first."; return false; }
  if (std::any_of(s.meta.tags.begin(), s.meta.tags.end(), [&](const std::string &x) { return lower(x) == lower(t); })) { s.error = "That tag is already on."; return false; }
  if (!isCurated(t) && size_t(std::count_if(s.meta.tags.begin(), s.meta.tags.end(), [](const std::string &x) { return !isCurated(x); })) >= MaxCustomTags) {
    s.error = "Up to " + std::to_string(MaxCustomTags) + " custom tags."; return false;
  }
  s.meta.tags.push_back(t); s.tagDraft.clear(); s.error.clear(); return true;
}
inline SheetOutcome sheetKey(SaveSheetState &s, Painter &measure, Key k, char32_t ch = 0) {
  SheetOutcome redraw{SheetOutcome::Redraw};
  if (k == Key::Tab || k == Key::BackTab) {
    Rect prior = s.focus == SheetField::Tag ? layout::sheetChip(int(sheetTags(s.meta).size())) : s.keyboardFocus.w ? s.keyboardFocus : sheetTextRect(s);
    // Leaving an unfinished custom tag is reversible; Enter is the explicit commit.
    s.focus = SheetField::None; s.tagDraft.clear();
    s.keyboardFocus = nextFocus(sheetStops(s), prior, k == Key::BackTab);
    using namespace layout;
    if (sameRect(s.keyboardFocus, SheetName)) s.focus = SheetField::Name;
    else if (sameRect(s.keyboardFocus, SheetAuthor)) s.focus = SheetField::Author;
    else if (sameRect(s.keyboardFocus, SheetModWheel)) s.focus = SheetField::ModWheel;
    else if (sameRect(s.keyboardFocus, SheetNotes)) s.focus = SheetField::Notes;
    return redraw;
  }
  if ((k == Key::Enter || (k == Key::Char && ch == U' ')) && s.focus == SheetField::None && s.keyboardFocus.w) {
    Rect r = s.keyboardFocus; auto stops = sheetStops(s);
    if (std::none_of(stops.begin(), stops.end(), [&](Rect x) { return sameRect(x, r); })) { s.keyboardFocus = {}; return redraw; }
    auto action = sheetClick(s, r.x + r.w / 2, r.y + r.h / 2); s.keyboardFocus = r; return action;
  }
  if (s.focus == SheetField::Tag) { // Enter adds the tag, Escape leaves tag entry (not the sheet)
    if (k == Key::Escape) { s.focus = SheetField::None; s.tagDraft.clear(); s.error.clear(); return redraw; }
    if (k == Key::Enter) { if (commitTag(s)) s.focus = SheetField::None; return redraw; }
    if (k == Key::Backspace) { if (s.tagDraft.empty()) return {}; popCodePoint(s.tagDraft); return redraw; }
    if (k != Key::Char || ch < 0x20 || ch == ',' || ch == '#') return {};
    std::string next = s.tagDraft; appendCodePoint(next, ch);
    if (utf8Length(next) > MaxTagChars || measure.textWidth(next, layout::Text9, false) + 2 > layout::SheetTagField.w - 2 * layout::Pad) return {};
    s.tagDraft = next; s.error.clear(); return redraw;
  }
  if (k == Key::Escape) return {SheetOutcome::Cancel};
  if (k == Key::Enter && s.focus != SheetField::Notes) return {SheetOutcome::Save};
  std::string *f = s.focus == SheetField::Name ? &s.meta.name : s.focus == SheetField::Author ? &s.meta.author
                  : s.focus == SheetField::ModWheel ? &s.meta.hints.modWheel : s.focus == SheetField::Notes ? &s.meta.notes : nullptr;
  if (!f) return {};
  size_t limit = s.focus == SheetField::Name ? MaxNameChars : s.focus == SheetField::Author ? MaxAuthorChars : s.focus == SheetField::ModWheel ? MaxHintChars : MaxNotesChars;
  if (k == Key::Backspace) { if (f->empty()) return {}; popCodePoint(*f); s.error.clear(); return redraw; }
  if (k == Key::Enter) ch = '\n'; else if (k != Key::Char || ch < 0x20) return {};
  std::string next = *f; appendCodePoint(next, ch);
  if (utf8Length(next) > limit) return {};
  if (s.focus == SheetField::Name && !nameFits(measure, next)) return {};
  *f = next; s.error.clear(); return redraw;
}
// Validates before saving; on failure sets s.error and returns false.
inline bool sheetReady(SaveSheetState &s) {
  s.meta = sanitized(s.meta);
  if (s.meta.name.empty()) { s.error = "Give the preset a name."; s.focus = SheetField::Name; return false; }
  return true;
}
} // namespace xs::presets
