// GPL-2.0-or-later. MUTATE sheet: declared grid (same frame as the save sheet), rows in
// the design's order, hit testing, keys, outcomes. No Windows.
#include "PresetMutateSheet.h"
#include <cstdlib>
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
  check(MutSheet.x == Sheet.x && MutSheet.w == Sheet.w && MutSheet.y >= 48 && MutSheet.b() <= 568 && on4(MutSheet), "same frame as the save sheet, inside the face");
  check(MutSheet.y - 48 == 568 - MutSheet.b() && MutH % 8 == 0, "exactly centred in the face on grid");
  for (int i = 0; i < 4; ++i) check(onColumns(mutMode(i)) && onColumns(mutButton(i)) && mutButton(i).x == mutMode(i).x && mutButton(i).w == mutMode(i).w, "MODE buttons and the footer buttons share the 2-column grid");
  for (int i = 0; i < 2; ++i) check(mutTarget(i).x == mutMode(i).x && mutTarget(i).w == mutMode(i).w, "INTO buttons under the first two MODE buttons");
  check(MutOption.x == mutMode(2).x && MutOption.r() == mutMode(3).r() && MutOption.y == mutTarget(0).y, "PARTNER/CATEGORY fills the INTO row's right half");
  for (int i = 0; i < ms::CandidateCount; ++i) check(onColumns(mutTile(i)) && mutTile(i).x == mutButton(i % 4).x && mutTile(i).w == mutButton(i % 4).w && on4(mutTile(i)), "tiles on the button columns");
  for (Rect r : {MutStrength, MutSeed, MutOption, MutStrict, MutNote, MutHold, MutResult, mutKeep(0), mutKeep(15), mutGuard(0), mutGuard(6), mutRejected(0)}) check(onColumns(r) && on4(r), "control spans whole columns, on the 4 px module");
  for (Rect r : {mutButton(3), MutSeed, MutResult, MutOption, mutKeep(14), mutKeep(15), mutTile(3), mutTile(7)}) check(r.r() == MutSheet.r() - Pad, "full rows end at the sheet's inner edge");
  check(MutStrict.x == mutMode(0).x && MutNote.x == mutMode(1).x && MutHold.x == mutMode(2).x && MutResult.x == MutStrict.x && MutResult.w == SheetFieldW, "TEST row on the 2-column grid");
  check(MutStrength.r() + Gap == MutSeed.x && MutStrength.w == sheetSpan(6) && MutSeed.w == sheetSpan(2), "STRENGTH 6 + SEED 2");
  // Rhythm: 24 px rows on a 32 pitch, chip rows on the 20 pitch, 8 inside a group, GroupGap (12) between groups.
  check(mutTarget(0).y - mutMode(0).y == SheetRowPitch && MutStrength.y - mutTarget(0).y == SheetRowPitch, "24 px rows on the 32 pitch");
  check(mutKeep(0).y - MutStrength.b() == GroupGap && mutKeep(7).y - mutKeep(0).y == ChipPitchY && mutKeep(7).x == mutKeep(0).x && mutGuard(0).y - mutKeep(7).b() == Pad && mutRejected(0).y - mutGuard(0).y == ChipPitchY && mutRejected(3).x == mutGuard(3).x && MutStrict.y - mutRejected(0).b() == GroupGap, "LOCK 7 x 2 on the 20 pitch; REJECTED under GUARD; groups GroupGap apart");
  check(mutKeep(14).x == sheetCol(8) && mutKeep(15).y == mutKeep(7).y && mutKeep(14).y == mutKeep(0).y && mutGuard(6).x == mutKeep(6).x, "VOICING/CONTROLS stacked in column 8; GUARD under the sections");
  check(MutResult.y - MutStrict.b() == GroupGap && mutTile(0).y - MutResult.b() == Pad && mutTile(4).y - mutTile(0).b() == Gap && mutButton(0).y - mutTile(4).b() == GroupGap && MutSheet.b() - mutButton(0).b() == Pad, "tiles and buttons");
  check(MutThumbPoints * 2 == mutTile(0).w - 2 * Pad && MutTileH == Pad + MutThumbH + Gap + Pad + Pad, "thumbnail: whole pixels per point, equal insets");
  check(SheetLabelX + SheetLabelW + Gap == SheetFieldX && sheetTitle(MutSheet.y).y == MutSheet.y + Pad, "label column = column 0; title one pad in");
  // Behaviour
  ms::State s; s.from = "Dyson Swarm"; Recorder p; ms::draw(p, Palette{}, s); check(!p.outside && p.texts > 30, "draws inside the window");
  auto at = [&](Rect r, bool dbl = false) { return ms::click(s, r.x + r.w / 2, r.y + r.h / 2, dbl); };
  check(at(MutOption).kind == ms::Outcome::Redraw, "no option in MUTATE");
  at(mutMode(2)); check(s.mode == ms::Mode::Breed && s.optionRow() && at(MutOption).kind == ms::Outcome::PartnerMenu, "BREED shows PARTNER");
  at(mutMode(3)); check(at(MutOption).kind == ms::Outcome::CategoryMenu, "RANDOM shows CATEGORY");
  at(mutMode(0)); check(!s.optionRow(), "back to MUTATE hides it");
  at(mutTarget(1)); check(s.target == ms::Target::MorphB, "into MORPH B");
  ms::click(s, MutStrength.r() - 1, MutStrength.y + 4); check(s.strength == 100, "strength bar right end = 100 %");
  ms::click(s, MutStrength.x, MutStrength.y + 4); check(s.strength == 5, "strength never below 5 %");
  at(mutKeep(4)); at(mutKeep(13)); check(s.locks == ((1u << 4) | (1u << 13)), "KEEP section bits follow mutate::Section order");
  at(mutKeep(14)); at(mutKeep(15)); check(!s.keepVoicing && !s.keepControls && s.keep(4) && !s.keep(14), "VOICING and CONTROLS sit in the KEEP grid");
  check(ms::keepName(14) == "VOICING" && ms::keepName(15) == "CONTROLS" && ms::keepName(13) == "WAVETABLE", "KEEP names");
  at(mutGuard(6)); check(s.guards == 0x7F, "TOO FAR toggles on");
  at(MutStrict); at(MutNote); at(MutHold); check(s.strict == 2 && s.render == 3 && s.hold == 2, "strict/note/hold cycle");
  check(at(MutResult).kind == ms::Outcome::Redraw, "RESULT is read-only");
  check(at(mutTile(0)).kind == ms::Outcome::None, "empty tile does nothing");
  check(at(mutButton(MutKeepButton)).kind == ms::Outcome::None && at(mutButton(MutUndo)).kind == ms::Outcome::None, "KEEP needs a candidate, UNDO needs history");
  check(at(mutButton(MutGenerate)).kind == ms::Outcome::Generate && mutButton(MutGenerate).r() == MutSheet.r() - Pad, "GENERATE is the right-most (primary) button");
  s.tiles.resize(8); for (int i = 0; i < 8; ++i) { s.tiles[size_t(i)].distance = i / 8.; for (int k = 0; k < 64; ++k) s.tiles[size_t(i)].thumb[size_t(k)] = float(std::fabs(std::sin(k * .2 + i))); } s.generations = 2;
  s.ran = true; s.kept = 8; s.tried = 17; s.rejected[4] = 3;
  // Selected incompatible tile disables KEEP for MORPH B without disabling PATCH.
  s.tiles[1].morphBReason = "B NEEDS SAME USER TABLE - USE PATCH";
  check(at(mutTile(1), true).kind == ms::Outcome::Audition && !s.canKeep(1) &&
        !s.keepReason(1).empty(), "incompatible double-click cannot KEEP B");
  check(at(mutButton(MutKeepButton)).kind != ms::Outcome::Keep, "blocked KEEP cannot run");
  s.keyboardFocus = mutButton(MutKeepButton);
  check(ms::key(s, Key::Enter).kind != ms::Outcome::Keep, "stale keyboard KEEP focus cannot bypass incompatibility");
  check(at(mutTarget(0)).kind == ms::Outcome::TargetChanged && s.canKeep(1) &&
        s.keepReason(1).empty(), "PATCH target restores KEEP for selected tile");
  check(at(mutTarget(1)).kind == ms::Outcome::TargetChanged && !s.canKeep(1), "switch back to B blocks the same tile");
  { Recorder q; ms::draw(q, Palette{}, s); check(!q.outside, "tiles draw inside"); }
  auto o = at(mutTile(2)); check(o.kind == ms::Outcome::Audition && o.tile == 2 && s.selected == 2, "click auditions a tile");
  o = at(mutTile(4), true); check(o.kind == ms::Outcome::Keep && o.tile == 4, "double-click keeps a tile");
  check(at(mutButton(MutKeepButton)).kind == ms::Outcome::Keep && at(mutButton(MutUndo)).kind == ms::Outcome::Undo && at(mutButton(MutCancel)).kind == ms::Outcome::Cancel, "footer");
  o = ms::key(s, Key::Down); check(o.kind == ms::Outcome::Audition && o.tile == 5, "Down walks the tiles");
  s.selected = 7; o = ms::key(s, Key::Down); check(o.tile == 0, "tiles wrap");
  at(MutSeed); ms::key(s, Key::Backspace); ms::key(s, Key::Char, U'4'); ms::key(s, Key::Char, U'x'); ms::key(s, Key::Char, U'2');
  check(s.seedFocused && s.seed == 42 && s.seedText == "42", "seed takes digits only");
  check(ms::key(s, Key::Enter).kind == ms::Outcome::Generate && !s.seedFocused, "Enter in the seed generates");
  check(ms::key(s, Key::Escape).kind == ms::Outcome::Cancel, "Escape cancels");
  check(std::string(ms::distanceWord(.1)) == "NEAR" && std::string(ms::distanceWord(.3)) == "MID" && std::string(ms::distanceWord(.5)) == "FAR", "distance words = Candidate::label bands");
  s.busy = true; check(at(mutButton(MutGenerate)).kind == ms::Outcome::Stop && at(mutTile(1)).kind == ms::Outcome::None && ms::key(s, Key::Escape).kind == ms::Outcome::Stop, "while generating only STOP/CANCEL work");
  { ms::State kb; ms::key(kb, Key::Tab); check(sameRect(kb.keyboardFocus, mutMode(0)), "Tab focuses first MODE");
    ms::key(kb, Key::Tab); ms::key(kb, Key::Char, U' '); check(kb.mode == ms::Mode::Nearby, "Space selects focused mode");
    kb.keyboardFocus = MutStrength; ms::key(kb, Key::Right); check(kb.strength == 40, "focused strength takes arrow steps");
    ms::key(kb, Key::Tab); check(kb.seedFocused, "Tab goes to seed");
    ms::key(kb, Key::BackTab); check(sameRect(kb.keyboardFocus, MutStrength) && !kb.seedFocused, "Shift+Tab back to strength");
    kb.keyboardFocus = mutButton(MutGenerate); ms::key(kb, Key::BackTab);
    check(sameRect(kb.keyboardFocus, mutButton(MutCancel)), "Tab skips unavailable Keep and Undo");
    check(ms::key(kb, Key::Char, U' ').kind == ms::Outcome::Cancel, "Space cancels");
    check(ms::key(kb, Key::Enter).kind == ms::Outcome::Cancel, "Enter cancels instead of generating when CANCEL is focused");
    kb.keyboardFocus = mutMode(2); ms::key(kb, Key::Enter); check(kb.mode == ms::Mode::Breed, "Enter selects focused mode");
    kb.keyboardFocus = MutOption; check(ms::key(kb, Key::Enter).kind == ms::Outcome::PartnerMenu, "Enter opens focused partner menu");
    kb.keyboardFocus = MutStrength; int strength = kb.strength;
    check(ms::key(kb, Key::Enter).kind == ms::Outcome::Redraw && kb.strength == strength, "Enter on strength does not generate or alter its value");
    kb.keyboardFocus = mutButton(MutCancel);

    kb.busy = true; ms::key(kb, Key::Tab);
    check(ms::key(kb, Key::Char, U' ').kind == ms::Outcome::Stop, "Space can stop the busy operation");
    check(ms::key(kb, Key::Enter).kind == ms::Outcome::Stop, "Enter can stop the busy operation");
    kb.keyboardFocus = mutButton(MutUndo);
    check(ms::key(kb, Key::Enter).kind == ms::Outcome::Redraw, "Stale disabled focus cannot trigger a default action");
    kb.busy = false; kb.seedFocused = true;
    check(ms::click(kb, mutTile(0).x + 4, mutTile(0).y + 4).kind == ms::Outcome::Redraw && !kb.seedFocused, "empty tile clears seed caret and repaints");
    kb.keyboardFocus = MutStrength;
    check(ms::click(kb, mutButton(MutUndo).x + 4, mutButton(MutUndo).y + 4).kind == ms::Outcome::Redraw && !kb.keyboardFocus.w, "disabled button clears focus outline and repaints");
    check(ms::click(kb, mutButton(MutUndo).x + 4, mutButton(MutUndo).y + 4).kind == ms::Outcome::None, "disabled button with no focus remains a no-op");
    kb.busy = true; kb.keyboardFocus = mutButton(MutGenerate);
    check(ms::click(kb, mutTile(0).x + 4, mutTile(0).y + 4).kind == ms::Outcome::Redraw && !kb.keyboardFocus.w, "busy inactive target clears focus and repaints");

  }
  if (failures) { std::cerr << failures << " mutate sheet check(s) failed\n"; return 1; }
  std::cout << "mutate sheet tests passed\n"; return 0;
}
