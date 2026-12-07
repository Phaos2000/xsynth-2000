// GPL-2.0-or-later. GDI Painter for the preset browser and save sheet. Native layout
// coordinates are multiplied by `scale` (integer-rounded edges, like the editor's z()).
// Text uses Tahoma, non-antialiased, matching the editor. textWidth() always measures at
// 100% so the header-fit name rule does not depend on the display scale.
#pragma once
#ifdef _MSC_VER
#pragma comment(lib, "msimg32.lib") // AlphaBlend (modal dim)
#pragma comment(lib, "gdi32.lib")
#endif
#include "PresetBrowserView.h"
#include <cmath>
#include <windows.h>
namespace xs::presets {
class GdiPainter final : public Painter {
  HDC dc; double scale; HDC measureDc = nullptr;
  HFONT fonts[2][2]{}, measureFonts[2][2]{}; // [bold][size: 0=9 px, 1=11 px]
  static COLORREF ref(uint32_t c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); }
  int z(double v) const { return int(std::lround(v * scale)); }
  static HFONT make(int px, bool bold) {
    return CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY, DEFAULT_PITCH, L"Tahoma");
  }
  static std::wstring wide(const std::string &s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0); std::wstring w(size_t(n), L' ');
    if (n) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n); return w;
  }
  HFONT font(int px, bool bold) { auto &f = fonts[bold][px >= 11]; if (!f) f = make(z(px), bold); return f; }
  HFONT measureFont(int px, bool bold) { auto &f = measureFonts[bold][px >= 11]; if (!f) f = make(px, bold); return f; }
public:
  GdiPainter(HDC target, double s) : dc(target), scale(s) { measureDc = CreateCompatibleDC(nullptr); }
  ~GdiPainter() override {
    for (auto &row : fonts) for (auto f : row) if (f) DeleteObject(f);
    for (auto &row : measureFonts) for (auto f : row) if (f) DeleteObject(f);
    if (measureDc) DeleteDC(measureDc);
  }
  GdiPainter(const GdiPainter &) = delete; GdiPainter &operator=(const GdiPainter &) = delete;
  void fill(Rect r, uint32_t rgb) override {
    RECT q{z(r.x), z(r.y), z(r.r()), z(r.b())}; auto b = CreateSolidBrush(ref(rgb)); FillRect(dc, &q, b); DeleteObject(b);
  }
  void gradient(Rect r, uint32_t top, uint32_t bottom) override {
    int y0 = z(r.y), y1 = z(r.b()), n = std::max(1, y1 - y0);
    for (int y = y0; y < y1; ++y) {
      double t = n > 1 ? double(y - y0) / (n - 1) : 0;
      auto mix = [&](int shift) { return int(std::lround(((top >> shift) & 255) + ((((bottom >> shift) & 255)) - double((top >> shift) & 255)) * t)); };
      RECT q{z(r.x), y, z(r.r()), y + 1}; auto b = CreateSolidBrush(RGB(mix(16), mix(8), mix(0))); FillRect(dc, &q, b); DeleteObject(b);
    }
  }
  uint32_t light = 0x6E757D, dark = 0x0E1012, darkSunken = 0x4A5058;
  void bevel(Rect r, bool raised) override {
    uint32_t a = raised ? light : dark, b = raised ? dark : darkSunken; int t = std::max(1, z(1)) ;
    RECT q;
    auto bar = [&](int x0, int y0, int x1, int y1, uint32_t c) { q = {x0, y0, x1, y1}; auto br = CreateSolidBrush(ref(c)); FillRect(dc, &q, br); DeleteObject(br); };
    bar(z(r.x), z(r.y), z(r.r()), z(r.y) + t, a); bar(z(r.x), z(r.y), z(r.x) + t, z(r.b()), a);
    bar(z(r.x), z(r.b()) - t, z(r.r()), z(r.b()), b); bar(z(r.r()) - t, z(r.y), z(r.r()), z(r.b()), b);
  }
  void text(int x, int y, const std::string &utf8, int px, bool bold, uint32_t rgb, Align a, int maxWidth = 0) override {
    auto w = wide(utf8); auto old = SelectObject(dc, font(px, bold)); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, ref(rgb));
    int width = maxWidth > 0 ? maxWidth : 2000;
    int left = a == Align::Left ? x : a == Align::Center ? x - width / 2 : x - width;
    RECT q{z(left), z(y) - z(px), z(left + width), z(y) + z(px)};
    UINT h = a == Align::Left ? DT_LEFT : a == Align::Center ? DT_CENTER : DT_RIGHT;
    DrawTextW(dc, w.c_str(), int(w.size()), &q, h | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | (maxWidth > 0 ? DT_END_ELLIPSIS : 0));
    SelectObject(dc, old);
  }
  void textOnBaseline(int x, int y, const std::string &utf8, int px, bool bold, uint32_t rgb, Align a, int maxWidth = 0, int referencePx = layout::Text11) override {
    auto w = wide(utf8); auto old = SelectObject(dc, font(referencePx, false));
    TEXTMETRICW metrics{}; GetTextMetricsW(dc, &metrics);
    // Match DrawText's vertically centred reference font at this device scale.
    const int baseline = z(y) - z(referencePx) +
      (2 * z(referencePx) - metrics.tmHeight) / 2 + metrics.tmAscent;
    SelectObject(dc, font(px, bold));
    if (maxWidth > 0) {
      SIZE size{}; auto fits = [&](const std::wstring &str) { GetTextExtentPoint32W(dc, str.c_str(), int(str.size()), &size); return size.cx <= z(maxWidth); };
      if (!fits(w)) {
        const std::wstring dots = L"...";
        while (!w.empty() && !fits(w + dots)) {
          wchar_t last = w.back(); w.pop_back();
          if (last >= 0xDC00 && last <= 0xDFFF && !w.empty() && w.back() >= 0xD800 && w.back() <= 0xDBFF) w.pop_back();
        }
        w += dots; if (!fits(w)) w.clear();
      }
    }
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, ref(rgb));
    UINT previous = SetTextAlign(dc, TA_BASELINE | (a == Align::Left ? TA_LEFT : a == Align::Center ? TA_CENTER : TA_RIGHT));
    TextOutW(dc, z(x), baseline, w.c_str(), int(w.size()));
    SetTextAlign(dc, previous); SelectObject(dc, old);
  }
  int textWidth(const std::string &utf8, int px, bool bold) override {
    auto w = wide(utf8); auto old = SelectObject(measureDc, measureFont(px, bold)); SIZE s{};
    GetTextExtentPoint32W(measureDc, w.c_str(), int(w.size()), &s); SelectObject(measureDc, old); return s.cx;
  }
  void star(int cx, int cy, int radius, bool filled, uint32_t rgb) override {
    POINT p[10];
    for (int i = 0; i < 10; ++i) { double r = (i % 2 ? radius * 0.45 : radius), a = i * 3.14159265358979 / 5;
      p[i] = {LONG(std::lround((cx + r * std::sin(a)) * scale)), LONG(std::lround((cy - r * std::cos(a)) * scale))}; }
    auto pen = CreatePen(PS_SOLID, 1, ref(rgb)); auto brush = filled ? CreateSolidBrush(ref(rgb)) : (HBRUSH)GetStockObject(NULL_BRUSH);
    auto op = SelectObject(dc, pen); auto ob = SelectObject(dc, brush); Polygon(dc, p, 10); SelectObject(dc, op); SelectObject(dc, ob);
    DeleteObject(pen); if (filled) DeleteObject(brush);
  }
  void dim(Rect r, double amount) override {
    // Blend black over the area with AlphaBlend from a 1x1 source.
    HDC src = CreateCompatibleDC(dc); BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB};
    void *bits = nullptr; HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) { *static_cast<uint32_t *>(bits) = 0; auto old = SelectObject(src, bmp);
      BLENDFUNCTION bf{AC_SRC_OVER, 0, BYTE(std::lround(std::clamp(amount, 0.0, 1.0) * 255)), 0};
      AlphaBlend(dc, z(r.x), z(r.y), z(r.r()) - z(r.x), z(r.b()) - z(r.y), src, 0, 0, 1, 1, bf); SelectObject(src, old); }
    if (bmp) DeleteObject(bmp); DeleteDC(src);
  }
};
} // namespace xs::presets
