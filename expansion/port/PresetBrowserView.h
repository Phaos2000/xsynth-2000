// GPL-2.0-or-later. Preset browser overlay and save sheet: state, drawing through an
// abstract Painter, hit testing and keyboard text entry. Windows-free; the editor supplies
// a Painter backed by its own themed GDI helpers. Geometry: PresetBrowserLayout.h.
#pragma once
#include "PresetBrowserLayout.h"
#include "PresetLibrary.h"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace xs::presets {
using layout::Rect;
enum class Align { Left, Center, Right };
struct Palette { // theme roles, 0xRRGGBB; filled from theme::Style by the editor
  uint32_t panelTop, panelBottom, barTop, barBottom, field, buttonTop, buttonBottom, bevelLight, bevelDark;
  uint32_t text, dim, barText, readout, accent, accentFill, selectedRow, altRow, star;
};
struct Painter {
  virtual ~Painter() = default;
  virtual void fill(Rect r, uint32_t rgb) = 0;
  virtual void gradient(Rect r, uint32_t top, uint32_t bottom) = 0;
  virtual void bevel(Rect r, bool raised) = 0;   // raised: light top-left; sunken: dark top-left
  // y is the text's vertical centre; text is clipped with an ellipsis to maxWidth when > 0.
  virtual void text(int x, int y, const std::string &utf8, int px, bool bold, uint32_t rgb, Align a, int maxWidth = 0) = 0;
  virtual int textWidth(const std::string &utf8, int px, bool bold) = 0;
  virtual void star(int cx, int cy, int radius, bool filled, uint32_t rgb) = 0;
  virtual void dim(Rect r, double amount) = 0;   // darken what is already drawn (modal backdrop)
};

// ---------- shared widgets (like with like: one drawing per control kind) ----------
inline void region(Painter &p, const Palette &c, Rect r) { p.gradient(r, c.panelTop, c.panelBottom); p.bevel(r, true); }
inline void well(Painter &p, const Palette &c, Rect r) { p.fill(r, c.field); p.bevel(r, false); }
inline void sectionBar(Painter &p, const Palette &c, Rect r, const char *title) {
  p.gradient(r, c.barTop, c.barBottom); p.text(r.x + r.w / 2, r.y + r.h / 2, title, layout::Text9, true, c.barText, Align::Center);
}
inline void button(Painter &p, const Palette &c, Rect r, const std::string &label, bool on = false) {
  p.gradient(r, c.buttonTop, c.buttonBottom); p.bevel(r, true);
  if (on) { p.fill({r.x, r.y, r.w, 1}, c.accent); p.fill({r.x, r.b() - 1, r.w, 1}, c.accent); p.fill({r.x, r.y, 1, r.h}, c.accent); p.fill({r.r() - 1, r.y, 1, r.h}, c.accent); }
  p.text(r.x + r.w / 2, r.y + r.h / 2, label, layout::Text11, false, on ? c.readout : c.text, Align::Center, r.w - 8);
}
inline void chip(Painter &p, const Palette &c, Rect r, const std::string &label, bool on) {
  p.fill(r, on ? c.accentFill : c.buttonBottom);
  uint32_t edge = on ? c.accent : c.bevelDark;
  p.fill({r.x, r.y, r.w, 1}, edge); p.fill({r.x, r.b() - 1, r.w, 1}, edge); p.fill({r.x, r.y, 1, r.h}, edge); p.fill({r.r() - 1, r.y, 1, r.h}, edge);
  p.text(r.x + r.w / 2, r.y + r.h / 2, label, layout::Text9, false, on ? 0xFFFFFF : c.text, Align::Center, r.w - 4);
}
inline void textField(Painter &p, const Palette &c, Rect r, const std::string &value, const std::string &placeholder, bool focused) {
  well(p, c, r);
  bool empty = value.empty();
  std::string shown = empty ? placeholder : value;
  p.text(r.x + layout::Pad, r.y + r.h / 2, shown, layout::Text11, false, empty ? c.dim : c.text, Align::Left, r.w - 2 * layout::Pad);
  if (focused) {
    int w = empty ? 0 : p.textWidth(value, layout::Text11, false);
    int x = std::min(r.x + layout::Pad + w + 1, r.r() - layout::Pad);
    p.fill({x, r.y + 4, 1, r.h - 8}, c.readout);
    p.fill({r.x, r.y, r.w, 1}, c.accent);
  }
}
inline void dropdown(Painter &p, const Palette &c, Rect r, const std::string &value) {
  well(p, c, r); p.text(r.x + layout::Pad, r.y + r.h / 2, value, layout::Text11, false, c.text, Align::Left, r.w - 2 * layout::Pad - 8);
  int cx = r.r() - layout::Pad, cy = r.y + r.h / 2; for (int i = 0; i < 3; ++i) p.fill({cx - 3 + i, cy - 1 + i, 7 - 2 * i, 1}, c.readout);
}

// Text entry shared by the search box and the save sheet's fields (UTF-8, code-point aware).
inline void popCodePoint(std::string &s) { while (!s.empty()) { unsigned char last = static_cast<unsigned char>(s.back()); s.pop_back(); if ((last & 0xC0) != 0x80) break; } }
inline void appendCodePoint(std::string &s, char32_t c) {
  if (c < 0x80) s += char(c);
  else if (c < 0x800) { s += char(0xC0 | (c >> 6)); s += char(0x80 | (c & 63)); }
  else if (c < 0x10000) { s += char(0xE0 | (c >> 12)); s += char(0x80 | ((c >> 6) & 63)); s += char(0x80 | (c & 63)); }
  else { s += char(0xF0 | (c >> 18)); s += char(0x80 | ((c >> 12) & 63)); s += char(0x80 | ((c >> 6) & 63)); s += char(0x80 | (c & 63)); }
}

// ======================= Browser =======================
struct BrowserState {
  Query query;
  bool searchFocused = false;
  int scroll = 0;          // first visible row
  int selected = -1;       // entry index (the preset currently heard)
  int tagPage = 0;         // which page of curated tags the strip shows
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

inline void drawBrowser(Painter &p, const Palette &c, const Library &lib, const BrowserState &s) {
  using namespace layout;
  region(p, c, Overlay);
  // Top bar
  textField(p, c, Search, s.query.text, "Search  (a:author  #tag)", s.searchFocused);
  const char *scopes[] = {"ALL", "FACTORY", "USER"};
  for (int i = 0; i < 3; ++i) button(p, c, scope(i), scopes[i], int(s.query.scope) == i);
  button(p, c, FavouritesOnly, "", s.query.favouritesOnly); p.star(FavouritesOnly.x + Button / 2, FavouritesOnly.y + Button / 2, 6, s.query.favouritesOnly, c.star);
  button(p, c, SortButton, SortNames[int(s.query.sort)]);
  p.text(CountX, TopY + Button / 2, std::to_string(s.list.size()) + " of " + std::to_string(lib.entries.size()) + " presets", Text11, false, c.dim, Align::Left);
  button(p, c, Import, "IMPORT..."); button(p, c, Folder, "FOLDER...");
  // Left column facets
  region(p, c, LeftCol);
  auto row = [&](Rect r, const std::string &label, int count, bool on) {
    if (on) p.fill(r, c.selectedRow);
    p.text(r.x + Pad, r.y + r.h / 2, label, Text11, false, on ? c.readout : c.text, Align::Left, r.w - 40);
    p.text(r.r() - Pad, r.y + r.h / 2, std::to_string(count), Text9, false, c.dim, Align::Right);
  };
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
  if (pages > 1) chip(p, c, stripChip(StripSlots - 1), "more " + std::to_string(s.tagPage % pages + 1) + "/" + std::to_string(pages), false);
  // List
  well(p, c, List); p.gradient(ListHeader, c.barTop, c.barBottom);
  int hy = ListHeader.y + ListHeader.h / 2;
  p.star(ColStar, hy, 4, false, c.barText);
  p.text(ColName, hy, "NAME", Text9, true, c.barText, Align::Left); p.text(ColCategory, hy, "CATEGORY", Text9, true, c.barText, Align::Left);
  p.text(ColAuthor, hy, "AUTHOR", Text9, true, c.barText, Align::Left); p.text(ColTags, hy, "TAGS", Text9, true, c.barText, Align::Left);
  for (int i = 0; i < ListRows && s.scroll + i < int(s.list.size()); ++i) {
    int index = s.list[size_t(s.scroll + i)]; const auto &e = lib.entries[size_t(index)]; auto r = listRow(i); int cy = r.y + r.h / 2;
    bool sel = index == s.selected;
    if (sel) { p.fill(r, c.selectedRow); p.fill({r.x, r.y, r.w, 1}, c.accent); p.fill({r.x, r.b() - 1, r.w, 1}, c.accent); }
    else if ((s.scroll + i) % 2) p.fill(r, c.altRow);
    p.star(ColStar, cy, 4, lib.isFavourite(e), lib.isFavourite(e) ? c.star : c.dim);
    p.text(ColName, cy, e.meta.name, Text11, false, sel ? 0xFFFFFF : c.text, Align::Left, ColCategory - ColName - Pad);
    p.text(ColCategory, cy, CategoryNames[int(e.meta.category)], Text11, false, c.dim, Align::Left, ColAuthor - ColCategory - Pad);
    p.text(ColAuthor, cy, e.meta.author, Text11, false, c.dim, Align::Left, ColTags - ColAuthor - Pad);
    std::string t; for (auto &x : e.meta.tags) t += (t.empty() ? "" : ", ") + x;
    p.text(ColTags, cy, t, Text9, false, c.dim, Align::Left, Scrollbar.x - ColTags - Gap);
  }
  if (int(s.list.size()) > ListRows) {
    int n = int(s.list.size()), h = std::max(Row, Scrollbar.h * ListRows / n), y = Scrollbar.y + (Scrollbar.h - h) * s.scroll / std::max(1, n - ListRows);
    p.fill({Scrollbar.x, y, Scrollbar.w, h}, c.bevelLight);
  }
  // Info pane
  region(p, c, InfoCol);
  int y = RegionTop + Pad; sectionBar(p, c, {InfoX, y, InfoW, Bar}, "PRESET"); y += Bar + Gap;
  if (s.selected >= 0 && s.selected < int(lib.entries.size())) {
    const auto &e = lib.entries[size_t(s.selected)]; const auto &m = e.meta;
    p.text(InfoX, y + Row / 2, m.name, Text11, true, 0xFFFFFF, Align::Left, InfoW - 20);
    p.star(InfoStar.x + 6, InfoStar.y + 6, 6, lib.isFavourite(e), lib.isFavourite(e) ? c.star : c.dim); y += Row;
    p.text(InfoX, y + Line / 2, (m.author.empty() ? std::string("Unknown author") : m.author) + "  /  " + CategoryNames[int(m.category)] + "  /  " + e.pack(), Text9, false, c.dim, Align::Left, InfoW);
    y += Line + Gap;
    // Notes: greedy word wrap into at most 3 paragraph lines.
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
    for (int i = 0; i < 3; ++i) { if (i < int(lines.size())) p.text(InfoX, y + Line / 2, lines[size_t(i)], Text11, false, c.text, Align::Left, InfoW); y += Line; }
    y += Pad; sectionBar(p, c, {InfoX, y, InfoW, Bar}, "TAGS"); y += Bar + Gap;
    for (int i = 0; i < std::min<int>(int(m.tags.size()), 2 * InfoChips); ++i)
      chip(p, c, {InfoX + (i % InfoChips) * ChipPitchX, y + (i / InfoChips) * ChipPitchY, ChipW, ChipH}, m.tags[size_t(i)], false);
    y += 2 * Row + Gap; sectionBar(p, c, {InfoX, y, InfoW, Bar}, "PERFORMANCE"); y += Bar + Gap;
    auto kv = [&](const char *k, const std::string &v) { p.text(InfoX, y + Row / 2, k, Text11, false, c.dim, Align::Left); p.text(InfoValueX, y + Row / 2, v.empty() ? "-" : v, Text11, false, c.text, Align::Left, InfoCol.r() - Pad - InfoValueX); y += Row; };
    kv("Mod wheel", m.hints.modWheel); kv("Aftertouch", m.hints.aftertouch); kv("Velocity", m.hints.velocity);
    y += Pad; sectionBar(p, c, {InfoX, y, InfoW, Bar}, "DETAILS"); y += Bar + Gap;
    kv("Created", m.created); kv("Based on", m.basedOn.empty() ? "" : m.basedOn.name + " by " + m.basedOn.author);
  } else p.text(InfoX, y + Row / 2, "No preset selected", Text11, false, c.dim, Align::Left);
  // Footer
  button(p, c, Mutate, "MUTATE...");
  p.text(FooterHintX, FooterY + Button / 2, "Click a preset to hear it. CANCEL restores the sound you had before opening the browser.", Text11, false, c.dim, Align::Left, ColumnBrowse - Pad - FooterHintX);
  button(p, c, Cancel, "CANCEL"); button(p, c, Keep, "KEEP", true);
}

// What a click or key in the browser asks the editor to do.
struct BrowserOutcome { enum Kind { None, Redraw, Load, Cancel, Keep, Import, Folder, FavouriteChanged, Mutate, RowMenu } kind = None; int entry = -1; };

inline BrowserOutcome browserClick(BrowserState &s, Library &lib, int x, int y, bool doubleClick = false) {
  using namespace layout; BrowserOutcome redraw{BrowserOutcome::Redraw};
  s.searchFocused = Search.contains(x, y);
  if (s.searchFocused) return redraw;
  for (int i = 0; i < 3; ++i) if (scope(i).contains(x, y)) { s.query.scope = Scope(i); s.refresh(lib); return redraw; }
  if (FavouritesOnly.contains(x, y)) { s.query.favouritesOnly = !s.query.favouritesOnly; s.refresh(lib); return redraw; }
  if (SortButton.contains(x, y)) { s.query.sort = Sort((int(s.query.sort) + 1) % 5); s.refresh(lib); return redraw; }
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
  if (InfoStar.contains(x, y) && s.selected >= 0) { auto &e = lib.entries[size_t(s.selected)]; lib.setFavourite(e, !lib.isFavourite(e)); s.refresh(lib); return {BrowserOutcome::FavouriteChanged, s.selected}; }
  return {};
}
// Right-click on a list row selects it (without loading) and asks for the row menu.
inline BrowserOutcome browserRightClick(BrowserState &s, int x, int y) {
  for (int i = 0; i < layout::ListRows && s.scroll + i < int(s.list.size()); ++i)
    if (layout::listRow(i).contains(x, y)) { s.selected = s.list[size_t(s.scroll + i)]; return {BrowserOutcome::RowMenu, s.selected}; }
  return {};
}
inline bool browserWheel(BrowserState &s, int notches) {
  int before = s.scroll; int maxScroll = std::max(0, int(s.list.size()) - layout::ListRows);
  s.scroll = std::clamp(s.scroll - notches * 3, 0, maxScroll); return s.scroll != before;
}
// Keys: printable characters type into the search box (focused or not); Backspace edits;
// Up/Down move the selection and load it; Enter keeps; Escape cancels.
enum class Key { Char, Backspace, Up, Down, Enter, Escape };
inline BrowserOutcome browserKey(BrowserState &s, Library &lib, Key k, char32_t ch = 0) {
  BrowserOutcome redraw{BrowserOutcome::Redraw};
  switch (k) {
  case Key::Char: if (ch < 0x20) return {}; if (utf8Length(s.query.text) >= 64) return {}; appendCodePoint(s.query.text, ch); s.searchFocused = true; s.scroll = 0; s.refresh(lib); return redraw;
  case Key::Backspace: if (s.query.text.empty()) return {}; popCodePoint(s.query.text); s.refresh(lib); return redraw;
  case Key::Up: case Key::Down: { int next = step(s.list, s.selected, k == Key::Down ? 1 : -1); if (next < 0) return {}; s.selected = next; s.reveal(); return {BrowserOutcome::Load, next}; }
  case Key::Enter: return {BrowserOutcome::Keep};
  case Key::Escape: if (s.searchFocused && !s.query.text.empty()) { s.query.text.clear(); s.refresh(lib); return redraw; } return {BrowserOutcome::Cancel};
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
  bool canOverwrite = false;        // the loaded preset is the user's own file
  std::string error;                // shown above the buttons, e.g. "Name is required"
  std::string tagDraft;             // custom tag being typed (focus == Tag)
};
// Name rule: <= 24 characters and the name plus " *" fits the header name field at 100%.
inline bool nameFits(Painter &p, const std::string &name) {
  return utf8Length(name) <= MaxNameChars && p.textWidth(name + " *", layout::Text11, false) <= layout::HeaderTextWidth;
}
inline std::vector<std::string> sheetTags(const Meta &m, bool editingTag = false) {
  auto all = flatTags(); std::vector<std::string> out;
  int curatedSlots = layout::SheetChips * layout::SheetChipRows - 1; // last slot: "+ custom"
  if (editingTag) --curatedSlots;                                      // the entry field covers one more slot
  // Selected tags first so they are always visible, then the rest in vocabulary order.
  for (auto &t : m.tags) if (int(out.size()) < curatedSlots) out.push_back(t);
  for (auto &t : all) if (int(out.size()) < curatedSlots && std::none_of(out.begin(), out.end(), [&](const std::string &x) { return lower(x) == lower(t); })) out.push_back(t);
  return out;
}
inline void drawSaveSheet(Painter &p, const Palette &c, const SaveSheetState &s) {
  using namespace layout;
  p.dim({0, 0, 992, 568}, 0.55);
  region(p, c, Sheet); sectionBar(p, c, {Sheet.x + Pad, Sheet.y + 4, Sheet.w - 2 * Pad, Bar}, "SAVE PRESET");
  auto label = [&](int x, Rect f, const char *t) { p.text(x, f.y + f.h / 2, t, Text11, false, c.dim, Align::Left); };
  label(SheetLabelX, SheetName, "NAME"); textField(p, c, SheetName, s.meta.name, "", s.focus == SheetField::Name);
  p.text(SheetName.r() + Pad, SheetName.y + Button / 2, std::to_string(utf8Length(s.meta.name)) + " / " + std::to_string(MaxNameChars), Text9, false, c.dim, Align::Left);
  label(SheetLabelX, SheetAuthor, "AUTHOR"); textField(p, c, SheetAuthor, s.meta.author, "", s.focus == SheetField::Author);
  label(SheetRightLabelX, SheetCategory, "CATEGORY"); dropdown(p, c, SheetCategory, CategoryNames[int(s.meta.category)]);
  label(SheetLabelX, SheetFolder, "FOLDER");
  dropdown(p, c, SheetFolder, s.folder > 0 && s.folder < int(s.folders.size()) ? s.folders[size_t(s.folder)] : std::string(UserPack));
  button(p, c, SheetNewFolder, "+");
  label(SheetRightLabelX, SheetModWheel, "MOD WHEEL"); textField(p, c, SheetModWheel, s.meta.hints.modWheel, "", s.focus == SheetField::ModWheel);
  p.text(SheetLabelX, SheetTagsY + ChipH / 2, "TAGS", Text11, false, c.dim, Align::Left);
  bool editing = s.focus == SheetField::Tag;
  auto tags = sheetTags(s.meta, editing);
  for (int i = 0; i < int(tags.size()); ++i)
    chip(p, c, sheetChip(i), tags[size_t(i)], std::any_of(s.meta.tags.begin(), s.meta.tags.end(), [&](const std::string &t) { return lower(t) == lower(tags[size_t(i)]); }));
  if (editing) { // chip-height entry field, 9 px type like the chips, accent edge while focused
    well(p, c, SheetTagField); p.fill({SheetTagField.x, SheetTagField.b() - 1, SheetTagField.w, 1}, c.accent);
    bool empty = s.tagDraft.empty();
    p.text(SheetTagField.x + Gap, SheetTagField.y + ChipH / 2, empty ? std::string("new tag, Enter") : s.tagDraft + "|", Text9, false, empty ? c.dim : c.text, Align::Left, SheetTagField.w - 2 * Gap);
  } else chip(p, c, sheetChip(SheetChips * SheetChipRows - 1), "+ custom", false);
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
    if (s.focus == SheetField::Notes) p.fill({SheetNotes.x, SheetNotes.y, SheetNotes.w, 1}, c.accent);
  }
  p.text(SheetLabelX, SheetBasedY + Bar / 2, "BASED ON", Text11, false, c.dim, Align::Left);
  p.text(SheetFieldX, SheetBasedY + Bar / 2, s.meta.basedOn.empty() ? std::string("-") : s.meta.basedOn.name + " by " + s.meta.basedOn.author + ", kept automatically", Text11, false, c.readout, Align::Left, SheetFieldW);
  if (!s.error.empty()) p.text(SheetFieldX, SheetButtonsY + Button / 2, s.error, Text11, false, c.star, Align::Left, SheetCancel.x - Pad - SheetFieldX);
  button(p, c, SheetCancel, "CANCEL"); button(p, c, SheetExport, "EXPORT FILE..."); button(p, c, SheetSave, s.canOverwrite ? "SAVE" : "SAVE NEW", true);
}

struct SheetOutcome { enum Kind { None, Redraw, Cancel, Save, Export, CategoryMenu, FolderMenu, NewFolder, CustomTag } kind = None; };
inline SheetOutcome sheetClick(SaveSheetState &s, int x, int y) {
  using namespace layout; SheetOutcome redraw{SheetOutcome::Redraw};
  if (!Sheet.contains(x, y)) return {};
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
  if (s.focus == SheetField::Tag && SheetTagField.contains(x, y)) return {};
  if (sheetChip(SheetChips * SheetChipRows - 1).contains(x, y)) { s.focus = SheetField::Tag; s.tagDraft.clear(); return redraw; }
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
  if (s.focus == SheetField::Tag) { // Enter adds the tag, Escape leaves tag entry (not the sheet)
    if (k == Key::Escape) { s.focus = SheetField::None; s.tagDraft.clear(); s.error.clear(); return redraw; }
    if (k == Key::Enter) { if (commitTag(s)) s.focus = SheetField::None; return redraw; }
    if (k == Key::Backspace) { if (s.tagDraft.empty()) return {}; popCodePoint(s.tagDraft); return redraw; }
    if (k != Key::Char || ch < 0x20 || ch == ',' || ch == '#') return {};
    std::string next = s.tagDraft; appendCodePoint(next, ch);
    if (utf8Length(next) > MaxTagChars || measure.textWidth(next + "|", layout::Text9, false) > layout::SheetTagField.w - 2 * layout::Gap) return {};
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
