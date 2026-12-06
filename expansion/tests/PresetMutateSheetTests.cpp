// GPL-2.0-or-later. MUTATE sheet: declared grid (same frame as the save sheet), rows in
// the design's order, hit testing, keys, outcomes. No Windows.
#include "PresetMutateSheet.h"
#include <iostream>
using namespace xs::presets; using namespace xs::presets::layout; namespace ms = xs::presets::mutatesheet;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
struct Recorder final : Painter {
  bool outside = false; int texts = 0;
  void note(Rect r) { if (r.x < 0 || r.y < 0 || r.r() > 992 || r.b() > 568) outside = true; }
  void fill(Rect r, uint32_t) override { note(r); }
  void gradient(Rect r, uint32_t, uint32_t) override { note(r); }
  void bevel(Rect r, bool) override { note(r); }
  void text(int, int, const std::string &, int, bool, uint32_t, Align, int) override { ++texts; }
  int textWidth(const std::string &s, int px, bool) override { return int(s.size()) * (px >= 11 ? 6 : 5); }
  void star(int, int, int, bool, uint32_t) override {}
  void dim(Rect, double) override {}
};
static bool on4(Rect r) { return r.x % 4 == 0 && r.y % 4 == 0 && r.w % 4 == 0 && r.h % 4 == 0; }
int main() {
  // Grid: same frame as the save sheet, every rect on the 4 px module, inside the face.
  check(MutSheet.x == Sheet.x && MutSheet.w == Sheet.w && MutFieldX == SheetFieldX && MutSheet.y >= 48 && MutSheet.b() <= 568 && MutY % 4 == 0, "same frame as the save sheet, inside the face");
  for (int i = 0; i < 4; ++i) check(on4(mutMode(i)) && mutMode(i).x == sheetChip(i).x, "mode buttons on the chip columns");
  check(mutTarget(1).r() == MutSheet.r() - Pad && MutSeed.r() == MutSheet.r() - Pad && MutCategory.r() == MutSheet.r() - Pad && mutTile(6).r() == MutSheet.r() - Pad && mutLock(6).r() == MutSheet.r() - Pad, "right edges align");
  check(MutStrength.w == mutSpan(4) && MutSeed.x == mutCol(5) && MutPartner.w == SheetHalf && MutCategory.x == SheetRightFieldX, "strength 4 columns, seed 2, partner/category on the halves");
  check(MutGenerate.w == mutSpan(2) && MutUndo.w == HeaderButtonW && MutCancel.w == HeaderButtonW && MutGenerate.y == MutCancel.y, "declared exceptions: GENERATE 2 columns, 104 px footer");
  check(MutModeY < MutStrengthY && MutStrengthY < MutPartnerY && MutPartnerY < MutKeepY && MutKeepY < MutLockY && MutLockY < MutGuardY && MutGuardY < MutCandBarY && MutTileY < MutFooterY, "row order from the design");
  check(mutLock(13).y == MutLockY + Row && mutSetting(0).y == MutGuardY + Row && mutTile(0).h == MutTileH, "two chip rows for LOCK and GUARD");
  for (Rect r : {MutStrength, MutSeed, MutPartner, MutCategory, MutGenerate, MutUndo, MutKeep, MutCancel, mutKeep(0), mutLock(13), mutGuard(6), mutSetting(2), mutTile(3)}) check(on4(r), "rect on the 4 px grid");
  check(MutFooterY + Button + Pad == MutSheet.b(), "sheet ends one pad under the footer");
  // Behaviour
  ms::State s; s.from = "Dyson Swarm"; Recorder p; ms::draw(p, Palette{}, s); check(!p.outside && p.texts > 30, "draws inside the window");
  auto at = [&](Rect r, bool dbl = false) { return ms::click(s, r.x + r.w / 2, r.y + r.h / 2, dbl); };
  at(mutMode(2)); check(s.mode == ms::Mode::Breed && at(MutPartner).kind == ms::Outcome::PartnerMenu && at(MutCategory).kind == ms::Outcome::None, "BREED enables the partner menu only");
  at(mutMode(3)); check(at(MutCategory).kind == ms::Outcome::CategoryMenu, "RANDOM enables the category menu");
  at(mutTarget(1)); check(s.target == ms::Target::MorphB, "into MORPH B");
  ms::click(s, MutStrength.r() - 1, MutStrength.y + 4); check(s.strength == 100, "strength bar right end = 100 %");
  ms::click(s, MutStrength.x, MutStrength.y + 4); check(s.strength == 5, "strength never below 5 %");
  at(mutLock(4)); at(mutLock(13)); check(s.locks == ((1u << 4) | (1u << 13)), "lock bits follow mutate::Section order");
  at(mutGuard(6)); check(s.guards == 0x7F, "TOO FAR toggles on");
  at(mutKeep(0)); check(!s.keepVoicing, "KEEP VOICING toggles");
  at(mutSetting(0)); at(mutSetting(1)); at(mutSetting(2)); check(s.strict == 2 && s.render == 3 && s.time == 2, "strict/render/time cycle");
  check(at(mutTile(0)).kind == ms::Outcome::None, "empty tile does nothing");
  check(at(MutKeep).kind == ms::Outcome::None && at(MutUndo).kind == ms::Outcome::None, "KEEP needs a candidate, UNDO needs history");
  check(at(MutGenerate).kind == ms::Outcome::Generate, "GENERATE");
  s.tiles.resize(7); for (int i = 0; i < 7; ++i) { s.tiles[size_t(i)].distance = i / 7.; for (int k = 0; k < 64; ++k) s.tiles[size_t(i)].thumb[size_t(k)] = float(std::sin(k * .2 + i)); } s.generations = 2;
  { Recorder q; ms::draw(q, Palette{}, s); check(!q.outside, "tiles draw inside"); }
  auto o = at(mutTile(2)); check(o.kind == ms::Outcome::Audition && o.tile == 2 && s.selected == 2, "click auditions a tile");
  o = at(mutTile(4), true); check(o.kind == ms::Outcome::Keep && o.tile == 4, "double-click keeps a tile");
  check(at(MutKeep).kind == ms::Outcome::Keep && at(MutUndo).kind == ms::Outcome::Undo && at(MutCancel).kind == ms::Outcome::Cancel, "footer");
  o = ms::key(s, Key::Down); check(o.kind == ms::Outcome::Audition && o.tile == 5, "Down walks the tiles");
  s.selected = 6; o = ms::key(s, Key::Down); check(o.tile == 0, "tiles wrap");
  at(MutSeed); ms::key(s, Key::Backspace); ms::key(s, Key::Char, U'4'); ms::key(s, Key::Char, U'x'); ms::key(s, Key::Char, U'2');
  check(s.seedFocused && s.seed == 42 && s.seedText == "42", "seed takes digits only");
  check(ms::key(s, Key::Enter).kind == ms::Outcome::Generate && !s.seedFocused, "Enter in the seed generates");
  check(ms::key(s, Key::Escape).kind == ms::Outcome::Cancel, "Escape cancels");
  check(std::string(ms::distanceWord(.1)) == "near" && std::string(ms::distanceWord(.5)) == "mid" && std::string(ms::distanceWord(.9)) == "far", "distance words");
  if (failures) { std::cerr << failures << " mutate sheet check(s) failed\n"; return 1; }
  std::cout << "mutate sheet tests passed\n"; return 0;
}
