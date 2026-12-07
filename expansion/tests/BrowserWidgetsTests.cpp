// GPL-2.0-or-later. Reusable browser widgets (BrowserWidgets.h) at the arp pattern
// browser's sizes: "◀ 22 | 202 | ▶ 22" strip, list helpers, tag paging, search. No Windows.
#include "BrowserWidgets.h"
#include "Theme.h"
#include <iostream>
using namespace xs::widgets;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
struct Recorder final : Painter {
  std::vector<Rect> fills; std::vector<uint32_t> inks; int texts = 0; Rect bounds{0, 0, 992, 568}; bool outside = false;
  void note(Rect r) { if (r.x < bounds.x || r.y < bounds.y || r.r() > bounds.r() || r.b() > bounds.b()) outside = true; }
  void fill(Rect r, uint32_t) override { fills.push_back(r); note(r); }
  void gradient(Rect r, uint32_t, uint32_t) override { note(r); }
  void bevel(Rect r, bool) override { note(r); }
  void text(int, int, const std::string &, int, bool, uint32_t ink, Align, int) override { ++texts; inks.push_back(ink); }
  int textWidth(const std::string &s, int px, bool) override { return int(s.size()) * (px >= 11 ? 6 : 5); }
  void star(int, int, int, bool, uint32_t) override {}
  void dim(Rect, double) override {}
};
int main() {
  // Arp title strip: left edge on step cell 8 (x 550), 18 px like the tabs.
  constexpr auto arp = nameStrip(550, 52, 22, 202, 18, 0);
  static_assert(arp.field.x == 572 && arp.next.x == 774 && arp.next.r() == 796 && arp.field.h == 18);
  constexpr auto header = nameStrip(10, 16, 24, 195, 24, 4); // the preset header's proportions
  static_assert(header.field.x == 38 && header.next.x == 237);
  check(stripHit(arp, 551, 53) == -1 && stripHit(arp, 795, 69) == 1 && stripHit(arp, 600, 60) == 0 && stripHit(arp, 549, 60) == 2, "strip hit zones");
  Recorder p; Palette c{}; drawNameStrip(p, c, arp, "Acid Ratchet 04 *", 9);
  check(!p.outside && p.texts == 1, "strip draws inside the window");
  int glyphRows = 0; for (auto &r : p.fills) if (r.h == 1 && r.x >= arp.prev.x && r.r() <= arp.prev.r()) ++glyphRows;
  check(glyphRows == 9, "arrow glyph is 9 rows at 18 px");
  check(nameFits(p, "Acid Ratchet 04", 24, 202 - 8, 9) && !nameFits(p, std::string(25, 'a'), 24, 1000, 9) && !nameFits(p, std::string(24, 'a'), 24, 100, 9), "generic name rule");
  // List helpers
  check(scrollThumb({0, 0, 8, 100}, 0, 10, 5, 20).h == 0, "no thumb when everything fits");
  auto t = scrollThumb({0, 0, 8, 100}, 90, 10, 100, 20); check(t.h == 20 && t.b() == 100, "thumb at the end");
  check(wheelScroll(0, -1, 10, 100) == 3 && wheelScroll(2, 1, 10, 100) == 0 && wheelScroll(89, -1, 10, 100) == 90, "wheel scroll clamps");
  Recorder q; listRowBackground(q, c, {0, 0, 100, 20}, true, 0); check(q.fills.size() == 4, "selected row: full outline (not a fill)");
  Recorder f; facetRow(f, c, {0, 0, 100, 20}, "Pad", 3, true); check(f.fills.size() == 1 && f.fills[0].w == 100 && f.fills[0].h == 20, "facet active uses full fill, not selected outline");
  Recorder d; xs::presets::disabledButton(d, c, {0, 0, 100, 24}, "UNDO"); check(d.fills.size() == 1, "disabled action is flat without off-chip border");
  Recorder off; xs::presets::chip(off, c, {0, 0, 64, 16}, "PAD", false); check(off.fills.size() == 5, "off chip retains a distinct border");
  Recorder r2; listRowBackground(r2, c, {0, 0, 100, 20}, false, 1); check(r2.fills.size() == 1, "odd row tinted");
  // Use the same palette roles as presets::win::palette() across all supported themes.
  for (unsigned i = 0; i < xs::theme::Count; ++i) {
    auto &style = xs::theme::Styles[i];
    Palette themed{}; themed.text = style.primaryText; themed.field = style.fieldFace; themed.accentFill = style.activeSecondary;
    Recorder chipInk, facetInk;
    xs::presets::chip(chipInk, themed, {0, 0, 64, 16}, "PAD", true);
    facetRow(facetInk, themed, {0, 0, 100, 20}, "Pad", 3, true);
    check(chipInk.inks.size() == 1 && facetInk.inks.size() == 2 &&
      chipInk.inks[0] == facetInk.inks[0] && facetInk.inks[0] == facetInk.inks[1] &&
      xs::presets::contrast(chipInk.inks[0], themed.accentFill) >= 4.5, "active chip and facet label/count use matching readable ink in every theme");
  }
  // Tag paging
  std::vector<std::string> tags; for (int i = 0; i < 20; ++i) tags.push_back("t" + std::to_string(i));
  int pages = 0; auto page = tagPage(tags, 8, 0, pages); check(pages == 3 && page.size() == 7 && page[0] == "t0", "7 tags + more per page");
  page = tagPage(tags, 8, 5, pages); check(page[0] == "t14" && page.size() == 6, "pages wrap");
  page = tagPage({"a", "b"}, 8, 0, pages); check(pages == 1 && page.size() == 2, "single page has no more chip");
  // Search, same syntax as presets
  std::vector<std::string> pt = {"Ratchet", "Dark"};
  check(matches("acid", "Acid Ratchet 04", "Phaos", "Acid & Bass", pt) && matches("a:pha #dark", "x", "Phaos", "y", pt) && !matches("c:techno", "x", "Phaos", "Acid & Bass", pt), "search syntax");
  if (failures) { std::cerr << failures << " widget check(s) failed\n"; return 1; }
  std::cout << "browser widget tests passed\n"; return 0;
}
