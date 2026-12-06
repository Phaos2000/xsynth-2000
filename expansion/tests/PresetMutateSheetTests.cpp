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
  // Grid: the shared sheet grid; every control spans whole columns 1..8, labels in column 0.
  auto onColumns = [](Rect r) { int c = (r.x - sheetCol(0)) / ChipPitchX, n = (r.w + Gap) / ChipPitchX; return c >= 1 && r.x == sheetCol(c) && r.w == sheetSpan(n) && n >= 1 && c + n <= SheetCols; };
  for (bool o : {false, true}) {
    Rect sh = mutSheet(o);
    check(sh.x == Sheet.x && sh.w == Sheet.w && sh.y == MutY && sh.y >= 48 && sh.b() <= 568 && on4(sh), "same frame as the save sheet, inside the face");
    for (int i = 0; i < 4; ++i) check(onColumns(mutMode(i)) && onColumns(mutButton(o, i)) && mutButton(o, i).x == mutMode(i).x && mutButton(o, i).w == mutMode(i).w, "MODE buttons and the footer buttons share the 2-column grid");
    for (int i = 0; i < 2; ++i) check(mutTarget(i).x == mutMode(i).x && mutTarget(i).w == mutMode(i).w, "INTO buttons under the first two MODE buttons");
    for (int i = 0; i < ms::CandidateCount; ++i) check(onColumns(mutTile(o, i)) && mutTile(o, i).x == mutButton(o, i % 4).x && mutTile(o, i).w == mutButton(o, i % 4).w && on4(mutTile(o, i)), "tiles on the button columns");
    for (Rect r : {MutStrength, MutSeed, MutOption, mutResult(o), mutKeep(o, 0), mutKeep(o, 2), mutLock(o, 0), mutLock(o, 13), mutGuard(o, 0), mutGuard(o, 7), mutRender(o, 0), mutRender(o, 1)}) check(onColumns(r) && on4(r), "control spans whole columns, on the 4 px module");
    for (Rect r : {mutButton(o, 3), MutSeed, mutResult(o), mutGuard(o, 7), mutLock(o, 7), mutTile(o, 3)}) check(r.r() == sh.r() - Pad, "right edges at the sheet's inner edge");
    check(MutStrength.r() + Gap == MutSeed.x && MutStrength.w == sheetSpan(6) && MutSeed.w == sheetSpan(2) && MutOption.w == SheetAuthor.w, "STRENGTH 6 + SEED 2; PARTNER/CATEGORY = save-sheet field width");
    auto r = mutRows(o);
    check(MutTargetY - MutModeY == SheetRowPitch && MutStrengthY - MutTargetY == SheetRowPitch && r.lock - r.keep == ChipH + Pad && r.guard - r.lock == 2 * Row - Gap + Pad && r.footer + Button + Pad == sh.b(), "row rhythm");
    check(mutLock(o, 8).y == r.lock + Row && mutLock(o, 8).x == mutLock(o, 0).x && mutTile(o, 4).y == r.tiles + MutTileH + Gap, "second LOCK row and second tile row");
  }
  check(mutSheet(true).h - mutSheet(false).h == SheetRowPitch && mutSheet(true).b() <= 568 - 32, "the PARTNER/CATEGORY row adds exactly one row; the top never moves");
  check(SheetLabelX + SheetLabelW + Gap == SheetFieldX, "label column = column 0");
  // Behaviour
  ms::State s; s.from = "Dyson Swarm"; Recorder p; ms::draw(p, Palette{}, s); check(!p.outside && p.texts > 30, "draws inside the window");
  auto at = [&](Rect r, bool dbl = false) { return ms::click(s, r.x + r.w / 2, r.y + r.h / 2, dbl); };
  check(at(MutOption).kind == ms::Outcome::Redraw, "no option row in MUTATE");
  at(mutMode(2)); check(s.mode == ms::Mode::Breed && s.optionRow() && at(MutOption).kind == ms::Outcome::PartnerMenu, "BREED shows PARTNER");
  at(mutMode(3)); check(at(MutOption).kind == ms::Outcome::CategoryMenu, "RANDOM shows CATEGORY");
  at(mutMode(0)); check(!s.optionRow(), "back to MUTATE hides the row");
  at(mutTarget(1)); check(s.target == ms::Target::MorphB, "into MORPH B");
  ms::click(s, MutStrength.r() - 1, MutStrength.y + 4); check(s.strength == 100, "strength bar right end = 100 %");
  ms::click(s, MutStrength.x, MutStrength.y + 4); check(s.strength == 5, "strength never below 5 %");
  at(mutLock(false, 4)); at(mutLock(false, 13)); check(s.locks == ((1u << 4) | (1u << 13)), "lock bits follow mutate::Section order");
  at(mutGuard(false, 6)); check(s.guards == 0x7F, "TOO FAR toggles on");
  at(mutKeep(false, 0)); check(!s.keepVoicing, "KEEP VOICING toggles");
  at(mutGuard(false, 7)); at(mutRender(false, 0)); at(mutRender(false, 1)); check(s.strict == 2 && s.render == 3 && s.hold == 2, "strict/note/hold cycle");
  check(at(mutTile(false, 0)).kind == ms::Outcome::None, "empty tile does nothing");
  check(at(mutButton(false, 2)).kind == ms::Outcome::None && at(mutButton(false, 1)).kind == ms::Outcome::None, "KEEP needs a candidate, UNDO needs history");
  check(at(mutButton(false, 0)).kind == ms::Outcome::Generate, "GENERATE");
  s.tiles.resize(8); for (int i = 0; i < 8; ++i) { s.tiles[size_t(i)].distance = i / 7.; for (int k = 0; k < 64; ++k) s.tiles[size_t(i)].thumb[size_t(k)] = float(std::fabs(std::sin(k * .2 + i))); } s.generations = 2;
  { Recorder q; ms::draw(q, Palette{}, s); check(!q.outside, "tiles draw inside"); }
  auto o = at(mutTile(false, 2)); check(o.kind == ms::Outcome::Audition && o.tile == 2 && s.selected == 2, "click auditions a tile");
  o = at(mutTile(false, 4), true); check(o.kind == ms::Outcome::Keep && o.tile == 4, "double-click keeps a tile");
  check(at(mutButton(false, 2)).kind == ms::Outcome::Keep && at(mutButton(false, 1)).kind == ms::Outcome::Undo && at(mutButton(false, 3)).kind == ms::Outcome::Cancel, "footer");
  o = ms::key(s, Key::Down); check(o.kind == ms::Outcome::Audition && o.tile == 5, "Down walks the tiles");
  s.selected = 7; o = ms::key(s, Key::Down); check(o.tile == 0, "tiles wrap");
  at(MutSeed); ms::key(s, Key::Backspace); ms::key(s, Key::Char, U'4'); ms::key(s, Key::Char, U'x'); ms::key(s, Key::Char, U'2');
  check(s.seedFocused && s.seed == 42 && s.seedText == "42", "seed takes digits only");
  check(ms::key(s, Key::Enter).kind == ms::Outcome::Generate && !s.seedFocused, "Enter in the seed generates");
  check(ms::key(s, Key::Escape).kind == ms::Outcome::Cancel, "Escape cancels");
  check(std::string(ms::distanceWord(.1)) == "NEAR" && std::string(ms::distanceWord(.3)) == "MID" && std::string(ms::distanceWord(.5)) == "FAR", "distance words = Candidate::label bands");
  s.busy = true; check(at(mutButton(false, 0)).kind == ms::Outcome::Stop && at(mutTile(false, 1)).kind == ms::Outcome::None && ms::key(s, Key::Escape).kind == ms::Outcome::Stop, "while generating only STOP/CANCEL work");
  if (failures) { std::cerr << failures << " mutate sheet check(s) failed\n"; return 1; }
  std::cout << "mutate sheet tests passed\n"; return 0;
}
