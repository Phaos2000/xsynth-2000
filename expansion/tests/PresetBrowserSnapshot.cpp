// GPL-2.0-or-later. Renders the preset browser and save sheet with the real GDI painter
// (Tahoma, Graphite colours) to BMP files for visual review. Usage: snapshot <out-dir>
#include "PresetGdiPainter.h"
#include "PresetMutateSheet.h"
#include "PresetMenus.h"
#include <cstdio>
#include <string>
using namespace xs::presets;
static Palette graphite() {
  return {0x2A2E32, 0x1F2226, 0x3A4048, 0x23272C, 0x101215, 0x3A3F45, 0x26292E, 0x6E757D, 0x0E1012,
          0xD8DCE0, 0x8E98A3, 0xBFD4E6, 0x9FD3F5, 0x5FB4E8, 0x3D86B8, 0x1E3E58, 0x15181C, 0xE8C460};
}
static Library sample() {
  Library lib; const char *names[] = {"Cryo Choir", "Dyson Swarm", "Event Horizon Hum", "Glass Monsoon", "Hollow Orbit", "Ion Tether", "Lagrange Drift",
                                       "Neutrino Rain", "Relay Ghosts", "Saltwater Static", "Signal From Ceres", "Tidal Lock", "Vantablack Bloom", "Whale Telemetry",
                                       "Xenon Lullaby", "Zero-G Cathedral", "Aurora Furnace", "Black Ice Choir", "Pulsar Garden", "Quiet Reactor"};
  int n = 0;
  for (auto *name : names) {
    Entry e; e.source = Source::Factory; e.meta.name = name; e.meta.author = "Phaos"; e.meta.category = Category::Pad; e.meta.pack = "Xsynth 2000 Factory";
    e.meta.tags = {"Evolving", "Alien", n % 3 == 0 ? "Cold" : n % 3 == 1 ? "Morph" : "Glassy"}; e.meta.created = "2026-12-20";
    std::array<uint8_t, 16> b{}; b[15] = uint8_t(++n); e.meta.id = uuidFromBytes(b); lib.entries.push_back(e);
  }
  for (int i = 0; i < 30; ++i) { Entry e = lib.entries[size_t(i % 20)]; e.meta.name = "Bass " + std::to_string(i); e.meta.category = Category::Bass; std::array<uint8_t, 16> b{}; b[14] = 1; b[15] = uint8_t(i); e.meta.id = uuidFromBytes(b); lib.entries.push_back(e); }
  auto &d = lib.entries[1].meta; d.notes = "A swarm of detuned glassy partials that slowly orbit each other. MORPH walks A>B>C>D over about 40 s.";
  d.hints = {"density + brightness", "vibrato depth", "attack bloom"}; d.tags = {"Evolving", "Alien", "Morph", "Glassy", "Slow attack"};
  lib.setFavourite(lib.entries[0], true); lib.setFavourite(lib.entries[1], true); lib.setFavourite(lib.entries[4], true);
  return lib;
}
static bool save(const std::string &path, int w, int h, const uint32_t *px) {
  FILE *f = std::fopen(path.c_str(), "wb"); if (!f) return false;
  BITMAPFILEHEADER fh{0x4D42, DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + w * h * 4), 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
  BITMAPINFOHEADER ih{sizeof ih, w, -h, 1, 32, BI_RGB};
  std::fwrite(&fh, sizeof fh, 1, f); std::fwrite(&ih, sizeof ih, 1, f); std::fwrite(px, 4, size_t(w) * h, f); std::fclose(f); return true;
}
int main(int argc, char **argv) {
  std::string out = argc > 1 ? argv[1] : ".";
  auto lib = sample(); auto pal = graphite();
  for (int scale : {1, 2}) {
    for (int which = 0; which < 6; ++which) {
      int w = 992 * scale, h = 568 * scale; BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
      HDC dc = CreateCompatibleDC(nullptr); void *bits = nullptr; HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); auto old = SelectObject(dc, bmp);
      {
        GdiPainter p(dc, scale);
        p.gradient({0, 0, 992, 48}, 0x2E3236, 0x1A1D20);              // stand-in header
        p.text(12, 24, "XSYNTH 2000  (header stand-in)", 11, true, 0xBFD4E6, Align::Left);
        if (which == 0) {
          BrowserState s; s.query.scope = Scope::Factory; s.query.category = int(Category::Pad); s.query.tags = {"Evolving", "Alien"}; s.refresh(lib); s.selected = 1;
          // Right-click targets the hovered row without loading it or changing the selection.
          auto r = xs::presets::layout::listRow(6);
          auto context = scale == 2 ? browserRightClick(s, r.x + 120, r.y + 10) : BrowserOutcome{};
          drawBrowser(p, pal, lib, s);
          if (context.kind == BrowserOutcome::RowMenu) { static xs::menu::MenuState rm; rm.open(p, menus::rowMenu(lib, context.entry), r.x + 120, r.y + 10); drawMenu(p, pal, rm); }
        } else if (which >= 3) { // 3: MUTATE after a run; 4: BREED before a run; 5: incompatible RANDOM into B
          for (int y = 48; y < 568; y += 40) p.gradient({0, y, 992, 40}, 0x2A2E32, 0x1F2226);   // stand-in face
          namespace ms = xs::presets::mutatesheet; ms::State s; s.from = "Dyson Swarm"; s.setSeed(41377);
          s.locks = (1u << 4) | (1u << 6) | (1u << 8);
          if (which == 3 || which == 5) {
            s.ran = true; s.kept = 8; s.tried = 17; s.rejected[0] = 2; s.rejected[4] = 3; s.rejected[5] = 4;
            for (int i = 0; i < 8; ++i) { ms::Tile t; t.distance = .05 + .07 * i; for (int k = 0; k < 64; ++k) { double x = k / 63.; double att = std::min(1., x * (3 + i)); t.thumb[size_t(k)] = float(att * std::exp(-x * (.5 + .4 * (i % 4))) * (.75 + .25 * std::sin(x * (6 + 2 * i)))); } s.tiles.push_back(t); }
            s.selected = 2; s.generations = 2;
            if (which == 5) { s.mode = ms::Mode::Random; s.target = ms::Target::MorphB;
              s.tiles[2].morphBReason = "B NEEDS SAME USER TABLE - USE PATCH"; }
          } else { s.mode = ms::Mode::Breed; s.partner = "Reese Cathedral"; s.target = ms::Target::MorphB; s.strength = 20; }
          ms::draw(p, pal, s);
        } else if (which == 2) {
          using namespace xs::menu;
          for (int y = 48; y < 568; y += 40) p.gradient({0, y, 992, 40}, 0x2A2E32, 0x1F2226);
          struct Mod { int x, w; const char *label; bool changed; } mods[] = {{538, 198, "VCF A >", true}, {736, 144, "DISTORTION", false}, {224, 240, "EG1 (VCA)", false}};
          for (auto &m : mods) {
            Rect bar{m.x + 12, 52, m.w - 24, 14}; p.gradient(bar, 0x3A4048, 0x23272C);
            int tw = p.textWidth(m.label, 10, true); int cx = bar.x + bar.w / 2;
            p.text(cx, bar.y + 7, m.label, 10, true, 0xBFD4E6, Align::Center);
            drawIcon(p, pal, iconBox(cx + tw / 2, bar.y + 7), m.changed, false);
          }
          Menu items = {MenuItem::header("VCF A"), MenuItem::action("Copy", 1, "Ctrl+C"), MenuItem::action("Paste", 2, "Ctrl+V"), MenuItem::action("Unavailable action", 3).disabled(),
                        MenuItem::separator(), MenuItem::radio("Classic cutoff", 10, false).sound(true), MenuItem::radio("Hz cutoff", 11, true).sound(true),
                        MenuItem::check("Drive compensation", 12, true).sound(false), MenuItem::check("Key-follow resonance", 13, false).sound(true),
                        MenuItem::submenu("Mutate", {MenuItem::action("5 %", 20), MenuItem::action("10 %", 21), MenuItem::action("20 %", 22), MenuItem::action("40 %", 23)}),
                        MenuItem::separator(), MenuItem::action("Reset", 30), MenuItem::action("Randomize", 31)};
          static MenuState menu; menu.open(p, items, 700, 70);
          auto row = itemRect(menu.rect(0), menu.items(0), 9); menu.mouseMove(p, row.x + 10, row.y + 5);
          auto sub = itemRect(menu.rect(1), menu.items(1), 1); menu.mouseMove(p, sub.x + 10, sub.y + 5);
          drawMenu(p, pal, menu);
        } else {
          for (int y = 48; y < 568; y += 40) p.gradient({0, y, 992, 40}, 0x2A2E32, 0x1F2226);   // stand-in face
          SaveSheetState sheet; sheet.meta = derive(lib.entries[1].meta, lib.entries[2].meta.id, "someone", "2026-12-21", false);
          sheet.meta.name = "Dyson Swarm II"; sheet.meta.notes = "Darker take on Dyson Swarm: XMOD up, MORPH lane slowed to about 60 s.";
          sheet.meta.tags = {"Evolving", "Glassy", "Alien", "Morph", "Unison", "Slow attack"}; sheet.folders = {""};
          if (scale == 2) { sheet.meta.tags.push_back("Tape Warble"); sheet.focus = SheetField::Tag; sheet.tagDraft = "Squelch"; } // custom tag entry
          drawSaveSheet(p, pal, sheet);
        }
      }
      GdiFlush();
      auto name = out + "/" + (which == 5 ? "mutate-sheet-b-blocked" : which == 4 ? "mutate-sheet-breed" : which == 3 ? "mutate-sheet" : which == 2 ? "themed-menu" : which ? "preset-save" : "preset-browser") + (scale == 2 ? "@2x" : "") + ".bmp";
      bool ok = save(name, w, h, static_cast<uint32_t *>(bits));
      SelectObject(dc, old); DeleteObject(bmp); DeleteDC(dc);
      if (!ok) { std::fprintf(stderr, "could not write %s\n", name.c_str()); return 1; }
      std::printf("wrote %s\n", name.c_str());
    }
  }
  return 0;
}
