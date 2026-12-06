// GPL-2.0-or-later. Reusable browser pieces, shared by the preset browser and the arp
// pattern browser (ARP-DESIGN.md section 7): the "◀ name ▶" strip, facet rows, list
// rows, scroll thumb, tag paging, name fitting and search matching. Rect-parametric,
// drawn through presets::Painter in theme roles (presets::Palette). Windows-free.
#pragma once
#include "PresetBrowserLayout.h"
#include "PresetLibrary.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include "PresetPainter.h"
namespace xs::widgets {
using presets::Painter; using presets::Palette; using presets::Align; using presets::layout::Rect;

// ---- "◀ name ▶" strip ----
// prev/next are square-ish arrow buttons, field is the name well between them.
struct NameStrip { Rect prev, field, next; };
// x,y: top-left; arrowW / fieldW / h: sizes; gap between the three parts.
constexpr NameStrip nameStrip(int x, int y, int arrowW, int fieldW, int h, int gap) {
  return {{x, y, arrowW, h}, {x + arrowW + gap, y, fieldW, h}, {x + arrowW + gap + fieldW + gap, y, arrowW, h}};
}
// Arrow glyph: a filled triangle, `size` rows tall, centred in r.
inline void arrow(Painter &p, Rect r, bool left, int size, uint32_t rgb) {
  int cx = r.x + r.w / 2, cy = r.y + r.h / 2, half = size / 2;
  for (int row = -half; row <= half; ++row) {
    int len = half + 1 - std::abs(row);
    p.fill({left ? cx + 1 - len : cx - 1, cy + row, len, 1}, rgb);
  }
}
// Draws the strip; `label` already carries " *" when edited. textPx: 11 (header) or 9 (arp).
inline void drawNameStrip(Painter &p, const Palette &c, const NameStrip &s, const std::string &label, int textPx = presets::layout::Text11) {
  for (Rect r : {s.prev, s.next}) { p.gradient(r, c.buttonTop, c.buttonBottom); p.bevel(r, true); }
  int glyph = std::min(9, ((s.prev.h - 8) | 1));
  arrow(p, s.prev, true, glyph, c.text); arrow(p, s.next, false, glyph, c.text);
  p.fill(s.field, c.field); p.bevel(s.field, false);
  p.text(s.field.x + s.field.w / 2, s.field.y + s.field.h / 2, label, textPx, false, c.readout, Align::Center, s.field.w - 2 * presets::layout::Gap);
}
// -1 previous, +1 next, 0 the name field (opens the browser), 2 none.
inline int stripHit(const NameStrip &s, int x, int y) {
  if (s.prev.contains(x, y)) return -1;
  if (s.next.contains(x, y)) return 1;
  if (s.field.contains(x, y)) return 0;
  return 2;
}
// Name rule, generic: at most maxChars and name + " *" fits `width` at 100% in textPx.
inline bool nameFits(Painter &measure, const std::string &name, size_t maxChars, int width, int textPx) {
  return presets::utf8Length(name) <= maxChars && measure.textWidth(name + " *", textPx, false) <= width;
}

// ---- Facet row: "label ........ count", selected rows highlighted ----
// Selected rows (facet and list alike): selected fill with 1 px accent lines top and bottom.
inline void listRowBackground(Painter &p, const Palette &c, Rect r, bool selected, int index) {
  if (selected) { p.fill(r, c.selectedRow); p.fill({r.x, r.y, r.w, 1}, c.accent); p.fill({r.x, r.b() - 1, r.w, 1}, c.accent); }
  else if (index % 2) p.fill(r, c.altRow);
}
inline void facetRow(Painter &p, const Palette &c, Rect r, const std::string &label, int count, bool on) {
  using namespace presets::layout;
  listRowBackground(p, c, r, on, 0);
  p.text(r.x + Pad, r.y + r.h / 2, label, Text11, false, on ? c.readout : c.text, Align::Left, r.w - 40);
  p.text(r.r() - Pad, r.y + r.h / 2 + 1, std::to_string(count), Text9, false, c.dim, Align::Right); // 9 px on the 11 px baseline
}
struct Column { int x; const char *title; };
inline void listHeader(Painter &p, const Palette &c, Rect header, const std::vector<Column> &columns, int starX = -1) {
  p.gradient(header, c.barTop, c.barBottom); int cy = header.y + header.h / 2;
  if (starX >= 0) p.star(starX, cy, 4, false, c.barText);
  for (auto &col : columns) p.text(col.x, cy, col.title, presets::layout::Text9, true, c.barText, Align::Left);
}
// Scroll thumb inside `track` for a list showing `visible` of `total` rows from `first`.
inline Rect scrollThumb(Rect track, int first, int visible, int total, int minH) {
  if (total <= visible) return {track.x, track.y, track.w, 0};
  int h = std::max(minH, track.h * visible / total), y = track.y + (track.h - h) * first / std::max(1, total - visible);
  return {track.x, y, track.w, h};
}
inline void drawScroll(Painter &p, const Palette &c, Rect track, int first, int visible, int total, int minH) {
  auto t = scrollThumb(track, first, visible, total, minH); if (t.h) p.fill(t, c.bevelLight);
}
// Clamped first row after `notches` wheel notches (3 rows per notch).
inline int wheelScroll(int first, int notches, int visible, int total) { return std::clamp(first - notches * 3, 0, std::max(0, total - visible)); }

// ---- Tag paging: `slots` chips per page, the last slot is "more n/m" when needed ----
inline std::vector<std::string> tagPage(const std::vector<std::string> &all, int slots, int page, int &pages) {
  int per = std::max(1, slots - 1); pages = std::max(1, (int(all.size()) + per - 1) / per);
  if (int(all.size()) <= slots) { pages = 1; return all; }
  page = ((page % pages) + pages) % pages; std::vector<std::string> out;
  for (int i = page * per; i < std::min(int(all.size()), (page + 1) * per); ++i) out.push_back(all[size_t(i)]);
  return out;
}

// ---- Search: the preset browser's syntax (words, a:author, #tag, c:category) for any item ----
inline bool matches(const std::string &query, const std::string &name, const std::string &author, const std::string &category,
                    const std::vector<std::string> &tags, const std::string &notes = {}) {
  return presets::matchTerms(presets::parseSearch(query), name, author, category, tags, notes);
}
} // namespace xs::widgets
