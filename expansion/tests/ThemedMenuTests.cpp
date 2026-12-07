// GPL-2.0-or-later. Themed menu: grid layout, placement inside the window, mouse/keyboard,
// submenus, and the ≡ "changed from default" rule. No Windows.
#include "ThemedMenu.h"
#include "ModuleMenus.h"
#include "Layout.h"
#include <iostream>
using namespace xs::menu; 
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
struct Measure final : Painter {
  int texts = 0, fills = 0; bool outside = false;
  void fill(Rect r, uint32_t) override { ++fills; if (r.x < 0 || r.y < 0 || r.r() > WindowW || r.b() > WindowH) outside = true; }
  void gradient(Rect r, uint32_t, uint32_t) override { fill(r, 0); }
  void bevel(Rect r, bool) override { fill(r, 0); }
  void text(int, int, const std::string &, int, bool, uint32_t, Align, int) override { ++texts; }
  int textWidth(const std::string &s, int px, bool) override { return int(s.size()) * (px >= 11 ? 6 : 5); }
  void star(int, int, int, bool, uint32_t) override {}
  void dim(Rect, double) override {}
};
static Menu sample(bool driveDefault) {
  return {MenuItem::header("VCF A"), MenuItem::action("Copy", 1, "Ctrl+C"), MenuItem::action("Paste", 2).disabled(), MenuItem::separator(),
          MenuItem::radio("Classic cutoff", 10, false).sound(true), MenuItem::radio("Hz cutoff", 11, true).sound(true),
          MenuItem::check("Drive compensation", 12, !driveDefault).sound(driveDefault),
          MenuItem::submenu("Mutate", {MenuItem::action("5%", 20), MenuItem::action("10%", 21), MenuItem::action("20%", 22)}),
          MenuItem::separator(), MenuItem::action("Reset", 30)};
}
int main() {
  Measure p; MenuState s;
  check(!changed(sample(true)) && changed(sample(false)), "≡ tint only when a sound option is off default");
  Menu nested = {MenuItem::submenu("More", {MenuItem::check("Hidden option", 1, true).sound(false)})};
  check(changed(nested), "≡ tint looks inside submenus");
  nested[0].children[0].enabled = false; check(!changed(nested), "disabled options don't tint");
  s.open(p, sample(true), 100, 100);
  auto r = s.rect(0);
  check(r.w % Module == 0 && r.w >= MinWidth && r.x == 100 && r.y == 100, "width snapped to 4 px, at the anchor");
  check(r.h == 2 * PadY + HeaderH + 7 * RowH + 2 * SeparatorH, "height from row tokens");
  check(itemRect(r, s.items(0), 1).y == r.y + PadY + HeaderH && itemRect(r, s.items(0), 1).h == RowH, "rows stack on the row tokens");
  // Mouse: hover the submenu row opens it to the right, aligned with the row.
  auto sub = itemRect(r, s.items(0), 7);
  check(s.mouseMove(p, sub.x + 10, sub.y + 5).kind == MenuResult::Redraw && s.depth() == 2, "hover opens submenu");
  check(s.rect(1).x == r.r() && s.rect(1).y + PadY == sub.y, "submenu sits to the right, first row level with its parent row");
  auto pick = itemRect(s.rect(1), s.items(1), 1);
  auto res = s.click(p, pick.x + 5, pick.y + 5); check(res.kind == MenuResult::Picked && res.command == 21 && !s.isOpen(), "click picks from submenu and closes");
  s.open(p, sample(true), 100, 100); r = s.rect(0);
  auto dis = itemRect(r, s.items(0), 2); check(s.click(p, dis.x + 5, dis.y + 5).kind == MenuResult::None && s.isOpen(), "disabled item does nothing");
  auto sep = itemRect(r, s.items(0), 3); check(s.click(p, sep.x + 5, sep.y + 3).kind == MenuResult::None, "separator does nothing");
  check(s.click(p, 5, 5).kind == MenuResult::Closed && !s.isOpen(), "click outside closes");
  // Keyboard
  s.open(p, sample(true), 100, 100);
  s.key(p, MenuKey::Down); check(s.hover(0) == 1, "Down goes to the first selectable row (header skipped)");
  s.key(p, MenuKey::Down); check(s.hover(0) == 4, "Down skips disabled and separators");
  s.key(p, MenuKey::Up); s.key(p, MenuKey::Up); check(s.hover(0) == 9, "Up wraps to the last row");
  for (int i = 0; i < 5; ++i) s.key(p, MenuKey::Down);
  check(s.hover(0) == 7, "reach the submenu");
  s.key(p, MenuKey::Right); check(s.depth() == 2 && s.hover(1) == 0, "Right opens the submenu on its first row");
  s.key(p, MenuKey::Left); check(s.depth() == 1, "Left closes the submenu");
  res = s.key(p, MenuKey::Up); s.key(p, MenuKey::Up); res = s.key(p, MenuKey::Enter);
  check(res.kind == MenuResult::Picked && res.command == 11, "Enter picks");
  s.open(p, sample(true), 100, 100); check(s.key(p, MenuKey::Escape).kind == MenuResult::Closed, "Escape at the root closes");
  // Placement near the edges
  s.open(p, sample(true), 980, 560); r = s.rect(0);
  check(r.r() <= WindowW && r.b() <= WindowH && r.x == 980 - r.w && r.y == 560 - r.h, "flips left and up at the window edge");
  sub = itemRect(r, s.items(0), 7); s.mouseMove(p, sub.x + 10, sub.y + 5);
  check(s.depth() == 2 && s.rect(1).r() == r.x && s.rect(1).b() <= WindowH, "submenu flips to the left near the right edge");
  drawMenu(p, xs::presets::Palette{}, s); check(!p.outside && p.texts > 5, "menus draw inside the window");
  // Icon
  auto box = iconBox(200, 11); check(box.x == 204 && box.w == 16 && box.h == 16 && box.y + box.h / 2 == 11, "≡ icon 4 px after the label, centred on the header");
  Measure iconPlain, iconChanged;
  drawIcon(iconPlain, xs::presets::Palette{}, box, false, false);
  drawIcon(iconChanged, xs::presets::Palette{}, box, true, false);
  check(iconPlain.fills == 3 && iconChanged.fills == 4, "changed module icon adds a non-colour shape cue");
  // Module menu contents build against this API for every panel that has one.
  { auto s = xs::defaults(); for (int panel = 0; panel < 12; ++panel) if (hasModuleMenu(panel)) {
      check(!moduleMenu(panel, s, true).empty(), "module menu is empty");
      for (bool canPaste : {false, true}) {
        auto items = moduleMenu(panel, s, canPaste);
        int paste = 0;
        for (auto &item : items) if (item.command == 2 || item.command == 3) {
          ++paste; check(item.enabled, "unavailable Paste must not be shown disabled");
        }
        check(paste == (canPaste && (panel == 0 || panel == 2 || panel == 8 || panel == 9) ? 2 : 0), "only offer Paste and Paste to other with a compatible copy");
      }
    } }
  { using namespace xs;
    auto s=defaults();std::array<uint8_t,MatrixSlots> targets{};
    for(int slot=0;slot<MatrixSlots;++slot){
      targets[slot]=uint8_t(84+slot%6);
      writeSource([&](int id,double n){s[id]=n;},slot,slot%2?4:14);s[matrixId(slot,2)]=.75;
    }
    for(int l=0;l<4;++l)for(const auto&c:mainControls)if(c.id==5||c.id==6){
      const int lane=(l-1)*2+c.id-5;
      const unsigned expected=l?((1u<<lane)|(1u<<(lane+6))):0u;
      check(modulationRoutes(s,effectiveId(c,s,l),targets)==expected,"LFO tab pitch/filter marker selected wrong matrix rows");
    }
    s[matrixId(0,2)]=.5;writeSource([&](int id,double n){s[id]=n;},6,0);
    check(!modulated(s,lfoParam(1,1),targets),"Source OFF or zero amount left a direct depth marker");
  }
  { using namespace xs;
    auto state=defaults();std::array<uint8_t,MatrixSlots> targets{};
    for(int i=0;i<6;++i){targets[i]=uint8_t(DistMixDestination+i%3);state[matrixId(i)]=1.;state[matrixId(i,2)]=.75;}
    for(const auto&c:mainControls)if(c.id==DistMix||c.id==DistDrive){
      const unsigned expected=c.id==DistMix?9u:36u;
      for(double extension:{0.,.5,1.}){state[DriveExtension]=extension;check(modulationRoutes(state,effectiveId(c,state),targets)==expected,"face knob highlights incorrect DIST matrix rows");}
    }
    check(modulationRoutes(state,DriveExtension,targets)==36u&&modulationRoutes(state,DistOutput,targets)==18u,"compound Drive / menu-only Output Trim route map");
    check(!modulated(state,0,targets),"global DIST routes leaked a stale pitch marker");
    targets[11]=VcfBKeytrackDestination;state[matrixId(11)]=.4;state[matrixId(11,2)]=.75;
    check(modulationRoutes(state,VcfBKeytrack,targets)==1u<<11,"VCF B Keytrack marker misses its velocity route");
    check(!modulated(state,Keytrack,targets)&&!modulated(state,0,targets),"B route marks Filter A or the old pitch destination");
    state[matrixId(11,2)]=.5;check(!modulated(state,VcfBKeytrack,targets),"zero-amount B route still marked");
    state[matrixId(11,2)]=.75;state[matrixId(11)]=0;check(!modulated(state,VcfBKeytrack,targets),"disabled B route still marked");
    targets[11]=UnisonWidthDestination;state[matrixId(11)]=.6;
    check(modulationRoutes(state,Width,targets)==1u<<11,"Unison Width is missing its wheel marker");
    state[matrixId(11)]=.4;check(!modulated(state,Width,targets),"inactive velocity marked Unison Width");
    targets[11]=AmpVolumeDestination;state[matrixId(11)]=.6;
    check(modulationRoutes(state,23,targets)==1u<<11&&!modulated(state,Width,targets),"AMP Volume wheel marker");
    state[matrixId(11)]=.4;check(!modulated(state,23,targets),"inactive velocity marked AMP Volume");
    auto hasHeader=[](const Menu&m,const char*label){return std::any_of(m.begin(),m.end(),[&](auto&i){return i.kind==MenuItem::Kind::Header&&i.label==label;});};
    auto trimMenu=[&]{return moduleMenu(5,state,false,modulated(state,DistOutput,targets));};
    check(hasHeader(trimMenu(),"OUTPUT TRIM (MODULATED)"),"routed DIST output menu has no indicator");
    state[matrixId(1)]=.3;state[matrixId(4,2)]=.5;
    check(hasHeader(trimMenu(),"OUTPUT TRIM")&&!modulated(state,DistOutput,targets),"inactive routes mark DIST output");
  }
  if (failures) { std::cerr << failures << " failure(s)\n"; return 1; }
  std::cout << "themed menu tests passed\n"; return 0;
}
