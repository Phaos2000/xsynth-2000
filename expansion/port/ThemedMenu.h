// GPL-2.0-or-later. Themed context menus (replacing native Win32 popups) and the module
// "≡" menu icon. Windows-free: model, grid layout, input and drawing via presets::Painter.
//
// Grid (tech-wiki eurythmy rules, same tokens as the preset browser): rows 20, separators 8,
// header bars 16, padding 4 top/bottom and 8 left/right, check gutter 16, width snapped to
// the 4 px module with a 128 px minimum. Type 11 px (items) and 9 px bold (headers).
// Declared exception: the ≡ icon follows its module's centred label at a fixed 4 px gap,
// so its x comes from the label width rather than the module grid.
#pragma once
#include "PresetBrowserView.h"
#include <vector>
namespace xs::menu {
using presets::Painter; using presets::Palette; using presets::Align; using presets::layout::Rect;
inline constexpr int RowH = 20, SeparatorH = 8, HeaderH = 16, PadY = 4, PadX = 8, Gutter = 16, ArrowW = 12, HintGap = 16;
inline constexpr int MinWidth = 128, Module = 4, WindowW = 992, WindowH = 568, TextPx = 11, HeaderPx = 9;

struct MenuItem {
  enum class Kind { Action, Check, Radio, Submenu, Separator, Header } kind = Kind::Action;
  std::string label;
  std::string hint;            // right-aligned value or shortcut, e.g. "5 %" or "Ctrl+C"
  int command = 0;             // returned when picked
  bool enabled = true;
  bool checked = false;        // Check / Radio
  bool soundChanging = false;  // counts for the ≡ tint when not at default
  bool atDefault = true;
  std::vector<MenuItem> children;
  static MenuItem action(std::string l, int cmd, std::string h = {}) { MenuItem m; m.label = std::move(l); m.command = cmd; m.hint = std::move(h); return m; }
  static MenuItem check(std::string l, int cmd, bool on) { MenuItem m; m.kind = Kind::Check; m.label = std::move(l); m.command = cmd; m.checked = on; return m; }
  static MenuItem radio(std::string l, int cmd, bool on) { MenuItem m; m.kind = Kind::Radio; m.label = std::move(l); m.command = cmd; m.checked = on; return m; }
  static MenuItem submenu(std::string l, std::vector<MenuItem> c) { MenuItem m; m.kind = Kind::Submenu; m.label = std::move(l); m.children = std::move(c); return m; }
  static MenuItem separator() { MenuItem m; m.kind = Kind::Separator; return m; }
  static MenuItem header(std::string l) { MenuItem m; m.kind = Kind::Header; m.label = std::move(l); m.enabled = false; return m; }
  MenuItem &sound(bool isDefault) { soundChanging = true; atDefault = isDefault; return *this; }
  MenuItem &disabled() { enabled = false; return *this; }
  bool selectable() const { return enabled && kind != Kind::Separator && kind != Kind::Header; }
};
using Menu = std::vector<MenuItem>;

// True when any enabled sound-changing option, at any depth, is away from its default.
inline bool changed(const Menu &items) {
  for (auto &i : items) {
    if (!i.enabled) continue;
    if (i.soundChanging && !i.atDefault) return true;
    if (i.kind == MenuItem::Kind::Submenu && changed(i.children)) return true;
  }
  return false;
}
inline int itemHeight(const MenuItem &i) { return i.kind == MenuItem::Kind::Separator ? SeparatorH : i.kind == MenuItem::Kind::Header ? HeaderH : RowH; }
inline int snapUp(int v) { return (v + Module - 1) / Module * Module; }
inline int menuWidth(Painter &p, const Menu &items) {
  int label = 0, trailing = 0;
  for (auto &i : items) {
    label = std::max(label, p.textWidth(i.label, i.kind == MenuItem::Kind::Header ? HeaderPx : TextPx, i.kind == MenuItem::Kind::Header));
    int tail = i.hint.empty() ? 0 : p.textWidth(i.hint, TextPx, false);
    if (i.kind == MenuItem::Kind::Submenu) tail += ArrowW + (tail ? HintGap : 0);
    trailing = std::max(trailing, tail);
  }
  int w = PadX + Gutter + label + (trailing ? HintGap + trailing : 0) + PadX;
  return std::max(MinWidth, snapUp(w));
}
inline int menuHeight(const Menu &items) { int h = 2 * PadY; for (auto &i : items) h += itemHeight(i); return h; }
// Places a menu at (x, y), flipping left/up and clamping so it stays inside the window.
inline Rect place(int x, int y, int w, int h, int flipLeftAt = -1, int flipUpAt = -1) {
  if (x + w > WindowW) x = flipLeftAt >= 0 ? flipLeftAt - w : WindowW - w;
  if (y + h > WindowH) y = flipUpAt >= 0 && flipUpAt - h >= 0 ? flipUpAt - h : WindowH - h;
  return {std::max(0, x), std::max(0, y), w, h};
}
inline Rect itemRect(const Rect &menu, const Menu &items, int index) {
  int y = menu.y + PadY; for (int i = 0; i < index; ++i) y += itemHeight(items[size_t(i)]);
  return {menu.x + Module, y, menu.w - 2 * Module, itemHeight(items[size_t(index)])};
}

enum class MenuKey { Up, Down, Left, Right, Enter, Escape };
struct MenuResult { enum Kind { None, Redraw, Picked, Closed } kind = None; int command = 0; };
class MenuState {
  struct Level { const Menu *items; Rect rect; int hover = -1; };
  Menu root; std::vector<Level> levels;
  int indexAt(const Level &l, int x, int y) const {
    if (!l.rect.contains(x, y)) return -1;
    for (int i = 0; i < int(l.items->size()); ++i) if (itemRect(l.rect, *l.items, i).contains(x, y)) return i;
    return -1;
  }
  void openChild(Painter &p, size_t level, int index) {
    levels.resize(level + 1);
    const auto &item = (*levels[level].items)[size_t(index)];
    if (item.kind != MenuItem::Kind::Submenu || !item.enabled || item.children.empty()) return;
    auto row = itemRect(levels[level].rect, *levels[level].items, index);
    int w = menuWidth(p, item.children), h = menuHeight(item.children);
    levels.push_back({&item.children, place(levels[level].rect.r(), row.y - PadY, w, h, levels[level].rect.x, row.b() + PadY), -1});
  }
  int nextSelectable(const Level &l, int from, int dir) const {
    int n = int(l.items->size());
    for (int k = 1; k <= n; ++k) { int i = ((from + dir * k) % n + n) % n; if ((*l.items)[size_t(i)].selectable()) return i; }
    return -1;
  }
  MenuResult activate(Painter &p, size_t level, int index) {
    const auto &item = (*levels[level].items)[size_t(index)];
    if (!item.selectable()) return {};
    if (item.kind == MenuItem::Kind::Submenu) {
      openChild(p, level, index); if (levels.size() > level + 1) levels.back().hover = nextSelectable(levels.back(), -1, 1);
      return {MenuResult::Redraw};
    }
    int cmd = item.command; close(); return {MenuResult::Picked, cmd};
  }
public:
  bool isOpen() const { return !levels.empty(); }
  void open(Painter &p, Menu items, int x, int y) {
    root = std::move(items); levels.clear();
    levels.push_back({&root, place(x, y, menuWidth(p, root), menuHeight(root), x, y), -1});
  }
  void close() { levels.clear(); root.clear(); }
  size_t depth() const { return levels.size(); }
  Rect rect(size_t level) const { return levels[level].rect; }
  int hover(size_t level) const { return levels[level].hover; }
  const Menu &items(size_t level) const { return *levels[level].items; }
  MenuResult mouseMove(Painter &p, int x, int y) {
    for (size_t l = levels.size(); l-- > 0;) {
      int i = indexAt(levels[l], x, y); if (i < 0) continue;
      bool same = levels[l].hover == i && levels.size() == l + 2;
      levels[l].hover = (*levels[l].items)[size_t(i)].selectable() ? i : -1;
      if (!same) { levels.resize(l + 1); if (levels[l].hover >= 0) openChild(p, l, i); }
      return {MenuResult::Redraw};
    }
    return {};
  }
  MenuResult click(Painter &p, int x, int y) {
    for (size_t l = levels.size(); l-- > 0;) {
      int i = indexAt(levels[l], x, y);
      if (i >= 0) return activate(p, l, i);
      if (levels[l].rect.contains(x, y)) return {}; // padding or a separator
    }
    close(); return {MenuResult::Closed};
  }
  MenuResult key(Painter &p, MenuKey k) {
    if (levels.empty()) return {};
    auto &l = levels.back(); size_t at = levels.size() - 1;
    switch (k) {
    case MenuKey::Escape: case MenuKey::Left:
      if (levels.size() == 1) { if (k == MenuKey::Left) return {}; close(); return {MenuResult::Closed}; }
      levels.pop_back(); return {MenuResult::Redraw};
    case MenuKey::Up: case MenuKey::Down:
      l.hover = nextSelectable(l, l.hover < 0 && k == MenuKey::Up ? 0 : l.hover, k == MenuKey::Down ? 1 : -1); return {MenuResult::Redraw};
    case MenuKey::Right:
      if (l.hover >= 0 && (*l.items)[size_t(l.hover)].kind == MenuItem::Kind::Submenu) return activate(p, at, l.hover);
      return {};
    case MenuKey::Enter:
      return l.hover >= 0 ? activate(p, at, l.hover) : MenuResult{};
    }
    return {};
  }
};

inline void drawMenu(Painter &p, const Palette &c, const MenuState &s) {
  for (size_t l = 0; l < s.depth(); ++l) {
    auto r = s.rect(l); const auto &items = s.items(l);
    p.fill(r, c.panelBottom); p.bevel(r, true);
    for (int i = 0; i < int(items.size()); ++i) {
      const auto &it = items[size_t(i)]; auto row = itemRect(r, items, i); int cy = row.y + row.h / 2;
      if (it.kind == MenuItem::Kind::Separator) { p.fill({row.x + Module, cy - 1, row.w - 2 * Module, 1}, c.bevelDark); p.fill({row.x + Module, cy, row.w - 2 * Module, 1}, c.bevelLight); continue; }
      if (it.kind == MenuItem::Kind::Header) { p.gradient(row, c.barTop, c.barBottom); p.text(row.x + row.w / 2, cy, it.label, HeaderPx, true, c.barText, Align::Center, row.w - 8); continue; }
      bool hot = s.hover(l) == i;
      if (hot) { p.fill(row, c.selectedRow); p.fill({row.r() - 2, row.y, 2, row.h}, c.readout); }
      if (it.soundChanging && !it.atDefault && it.enabled) p.fill({row.x, row.y + 4, 2, row.h - 8}, c.accent); // "changed" marker
      uint32_t ink = !it.enabled ? c.dim : hot ? 0xFFFFFF : c.text;
      int gx = r.x + PadX, gy = cy;
      if (it.checked && it.kind == MenuItem::Kind::Check) { // 7x5 pixel check mark
        for (int k = 0; k < 3; ++k) p.fill({gx + 1 + k, gy - 1 + k, 1, 2}, c.readout);
        for (int k = 0; k < 4; ++k) p.fill({gx + 4 + k, gy + 1 - k, 1, 2}, c.readout);
      }
      if (it.checked && it.kind == MenuItem::Kind::Radio) p.fill({gx + 2, gy - 2, 4, 4}, c.readout);
      int labelX = r.x + PadX + Gutter, right = r.r() - PadX;
      if (it.kind == MenuItem::Kind::Submenu) { for (int k = 0; k < 4; ++k) p.fill({right - 4 + k, cy - 3 + k, 1, 7 - 2 * k}, ink); right -= ArrowW + HintGap; }
      if (!it.hint.empty()) { p.text(right, cy, it.hint, TextPx, false, it.enabled ? c.dim : c.dim, Align::Right); right -= p.textWidth(it.hint, TextPx, false) + HintGap; }
      p.text(labelX, cy, it.label, TextPx, false, ink, Align::Left, right - labelX);
    }
  }
}

// ---- The module ≡ icon ----
// Hit box 16x16 centred on the glyph; glyph is three 7 px bars 2 px apart, centred on the
// header bar's vertical centre. `labelRight` is where the centred label text ends.
inline Rect iconBox(int labelRight, int headerCenterY) { return {labelRight + 4, headerCenterY - 8, 16, 16}; }
inline void drawIcon(Painter &p, const Palette &c, Rect box, bool changedFromDefault, bool hot) {
  uint32_t ink = changedFromDefault ? c.accent : hot ? 0xFFFFFF : c.barText;
  int x = box.x + 4, cy = box.y + box.h / 2;
  for (int k = -1; k <= 1; ++k) p.fill({x, cy + 2 * k, 7, 1}, ink);
  if (changedFromDefault) p.fill({x + 9, cy - 2, 2, 5}, ink); // visible shape cue in the same hit box
}
} // namespace xs::menu
