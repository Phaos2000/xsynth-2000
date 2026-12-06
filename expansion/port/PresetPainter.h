// GPL-2.0-or-later. The Painter interface, theme roles and the basic themed widgets
// (region, well, section bar, button, chip, text field, dropdown) plus UTF-8 text entry.
// Shared by the preset browser, themed menus, the arp pattern browser. Windows-free.
#pragma once
#include "PresetBrowserLayout.h"
#include <cstdint>
#include <string>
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

} // namespace xs::presets
