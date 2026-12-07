// GPL-2.0-or-later. The Painter interface, theme roles and the basic themed widgets
// (region, well, section bar, button, chip, text field, dropdown) plus UTF-8 text entry.
// Shared by the preset browser, themed menus, the arp pattern browser. Windows-free.
#pragma once
#include "PresetBrowserLayout.h"
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <string>
namespace xs::presets {
using layout::Rect;
enum class Align { Left, Center, Right };
struct Palette { // theme roles, 0xRRGGBB; filled from theme::Style by the editor
  uint32_t panelTop, panelBottom, barTop, barBottom, field, buttonTop, buttonBottom, bevelLight, bevelDark;
  uint32_t text, dim, barText, readout, accent, accentFill, selectedRow, altRow, star;
};
// Contrast for filled, active controls: favour the theme's own text/field roles
// when legible, falling back to black/white only when neither reaches 4.5:1.
inline double luminance(uint32_t rgb) {
  auto linear = [](unsigned channel) { double v = channel / 255.0; return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
  return .2126 * linear((rgb >> 16) & 255) + .7152 * linear((rgb >> 8) & 255) + .0722 * linear(rgb & 255);
}
inline double contrast(uint32_t a, uint32_t b) {
  double x = luminance(a), y = luminance(b);
  return (std::max(x, y) + .05) / (std::min(x, y) + .05);
}
inline uint32_t activeInk(const Palette &c) {
  if (contrast(c.text, c.accentFill) >= 4.5) return c.text;
  if (contrast(c.field, c.accentFill) >= 4.5) return c.field;
  return contrast(0, c.accentFill) >= contrast(0xFFFFFF, c.accentFill) ? 0 : 0xFFFFFF;
}
struct Painter {
  virtual ~Painter() = default;
  virtual void fill(Rect r, uint32_t rgb) = 0;
  virtual void gradient(Rect r, uint32_t top, uint32_t bottom) = 0;
  virtual void bevel(Rect r, bool raised) = 0;   // raised: light top-left; sunken: dark top-left
  // y is the text's vertical centre; text is clipped with an ellipsis to maxWidth when > 0.
  virtual void text(int x, int y, const std::string &utf8, int px, bool bold, uint32_t rgb, Align a, int maxWidth = 0) = 0;
  // Mixed font sizes on a row: match the measured 11 px baseline. Portable recorders
  // can use the normal text primitive; the native painter overrides placement.
  virtual void textOnBaseline(int x, int y, const std::string &utf8, int px, bool bold, uint32_t rgb, Align a, int maxWidth = 0, int referencePx = layout::Text11) { (void)referencePx; text(x, y, utf8, px, bold, rgb, a, maxWidth); }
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
inline void outline(Painter &p, Rect r, uint32_t rgb) { p.fill({r.x, r.y, r.w, 1}, rgb); p.fill({r.x, r.b() - 1, r.w, 1}, rgb); p.fill({r.x, r.y, 1, r.h}, rgb); p.fill({r.r() - 1, r.y, 1, r.h}, rgb); }
// Roles: `on` = selected (1 px accent outline, readout text) for mode/scope choices;
// primaryButton = the sheet's default action (2 px accent bottom edge), never an outline.
inline void button(Painter &p, const Palette &c, Rect r, const std::string &label, bool on = false) {
  p.gradient(r, c.buttonTop, c.buttonBottom); p.bevel(r, true);
  if (on) outline(p, r, c.accent);
  p.text(r.x + r.w / 2, r.y + r.h / 2, label, layout::Text11, false, on ? c.readout : c.text, Align::Center, r.w - 8);
}
// Unavailable action: flat, no bevel, dim text (and it ignores clicks).
inline bool sameRect(Rect a, Rect b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
inline void focusOutline(Painter &p, const Palette &c, Rect r) {
  if (r.w > 4 && r.h > 4) { outline(p, {r.x + 2, r.y + 2, r.w - 4, r.h - 4}, c.readout); }
}
inline void disabledButton(Painter &p, const Palette &c, Rect r, const std::string &label) {
  p.fill(r, c.field); // flat, no outline or bevel: not an off chip
  p.text(r.x + r.w / 2, r.y + r.h / 2, label, layout::Text11, false, c.dim, Align::Center, r.w - 8);
}
inline void primaryButton(Painter &p, const Palette &c, Rect r, const std::string &label) {
  p.gradient(r, c.buttonTop, c.buttonBottom); p.bevel(r, true);
  p.fill({r.x + 1, r.b() - 3, r.w - 2, 2}, c.accent);
  p.text(r.x + r.w / 2, r.y + r.h / 2, label, layout::Text11, true, c.text, Align::Center, r.w - 8);
}
inline void chip(Painter &p, const Palette &c, Rect r, const std::string &label, bool on) {
  p.fill(r, on ? c.accentFill : c.buttonBottom);
  uint32_t edge = on ? c.accent : c.bevelDark;
  outline(p, r, edge);
  p.text(r.x + r.w / 2, r.y + r.h / 2, label, layout::Text9, false, on ? activeInk(c) : c.text, Align::Center, r.w - 4);
}
// An action at chip size (e.g. "+ custom" in the tag grid): the button role (raised, bevelled)
// at the chip's 64x16 and 9 px type, so it reads as an action, not as one more tag.
inline void chipButton(Painter &p, const Palette &c, Rect r, const std::string &label) {
  p.gradient(r, c.buttonTop, c.buttonBottom); p.bevel(r, true);
  p.text(r.x + r.w / 2, r.y + r.h / 2, label, layout::Text9, false, c.text, Align::Center, r.w - 4);
}
inline void textField(Painter &p, const Palette &c, Rect r, const std::string &value, const std::string &placeholder, bool focused) {
  well(p, c, r);
  bool empty = value.empty();
  std::string shown = empty ? placeholder : value;
  p.textOnBaseline(r.x + layout::Pad, r.y + r.h / 2, shown, layout::Text11, false, empty ? c.dim : c.text, Align::Left, r.w - 2 * layout::Pad);
  if (focused) {
    int w = empty ? 0 : p.textWidth(value, layout::Text11, false);
    int x = std::min(r.x + layout::Pad + w + 1, r.r() - layout::Pad);
    p.fill({x, r.y + 4, 1, r.h - 8}, c.readout);
    outline(p, r, c.accent); // focus: full 1 px accent outline (every editable field)
  }
}
// Dropdown: a well with the caret on the right. 24 high = 11 px text; 16 high (setting
// dropdown in a chip row) = 9 px text. Clicking opens a themed menu or cycles the value.
inline void caret(Painter &p, const Palette &c, Rect r) {
  int cx = r.r() - layout::Pad, cy = r.y + r.h / 2; for (int i = 0; i < 3; ++i) p.fill({cx - 3 + i, cy - 1 + i, 7 - 2 * i, 1}, c.readout);
}
inline void dropdown(Painter &p, const Palette &c, Rect r, const std::string &value) {
  well(p, c, r); bool compact = r.h < layout::Button;
  p.text(r.x + (compact ? layout::Gap : layout::Pad), r.y + r.h / 2, value, compact ? layout::Text9 : layout::Text11, false, c.text, Align::Left, r.w - (compact ? layout::Gap : layout::Pad) - 16);
  caret(p, c, r);
}
// Read-only readout: flat (no sunken well, which marks what can be edited), text at the
// fields' 8 px inset, a 1 px rule under it so the value keeps the field's extent.
inline void readout(Painter &p, const Palette &c, Rect r, const std::string &value, bool dim = false) {
  p.fill({r.x, r.b() - 1, r.w, 1}, c.bevelDark);
  p.text(r.x + layout::Pad, r.y + r.h / 2, value, layout::Text11, false, dim ? c.dim : c.text, Align::Left, r.w - 2 * layout::Pad);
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
