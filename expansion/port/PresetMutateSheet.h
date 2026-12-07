// GPL-2.0-or-later. MUTATE sheet (MUTATION-DESIGN.md section 6), on the shared sheet grid
// of PresetBrowserLayout.h: 9 columns of 64 on a 68 pitch, column 0 = labels (one per row),
// every control spans whole columns, every row is a label + controls, one height in every mode.
// Groups, top to bottom (8 px between rows of a group, GroupGap = 12 px between groups):
//   setup:   MODE (4 x 2 columns) | INTO (PATCH, MORPH B) + PARTNER or CATEGORY (4)
//            | STRENGTH (6) + SEED (2)
//   rules:   LOCK (14 sections on columns 1..7 in 2 rows; VOICING and CONTROLS stacked in
//            column 8) | GUARD (7 chips, fixed labels) + REJECTED (flat 9 px count centred under
//            each guard after a run, "-" before)
//   test:    STRICT, NOTE, HOLD (setting dropdowns, 2 each)
//   results: kept count on its own row, then 2 x 4 tiles of 2 columns (48 px level envelopes, 2 px per point)
//   actions: UNDO, CANCEL, KEEP..., GENERATE (primary on the right, as on the save sheet and in
//            the browser). UNDO and KEEP... are drawn disabled until they can act.
// Declared exceptions: SEED, PARTNER/CATEGORY, STRICT, NOTE and HOLD carry their caption
// inside the control (setting dropdowns); GUARD leaves column 8 free (7 guards); outside
// BREED/RANDOM the INTO row's right half is empty (the coordinator's "only the controls the mode
// uses" rule); chip-row labels use the 9 px reference baseline.
// Windows-free view + input; MutateController.h connects it to MutateGuard.h.
#pragma once
#include "PresetBrowserView.h" // Painter, widgets, Key, sheet grid
#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
namespace xs::presets {
namespace layout {
inline constexpr int MutTileH = 72, MutTileCols = 4, MutTileRows = 2, MutTileSpan = 2, MutLockCols = 7, MutLockRows = 2;
inline constexpr int MutThumbPoints = 58, MutThumbH = 44; // 58 points x 2 px = 116 = tile width - 2 pads
inline constexpr int MutModeOff = SheetTopY, MutTargetOff = MutModeOff + SheetRowPitch, MutStrengthOff = MutTargetOff + SheetRowPitch;
inline constexpr int MutLockOff = MutStrengthOff + Button + GroupGap, MutGuardOff = MutLockOff + MutLockRows * Row - Gap + Pad;
inline constexpr int MutRejectedOff = MutGuardOff + ChipPitchY; // flat counts under the guard chips
inline constexpr int MutRejectedH = 12; // read-only 9 px count, one module shorter than a chip
inline constexpr int MutTestOff = MutRejectedOff + MutRejectedH + GroupGap, MutResultsOff = MutTestOff + Button + GroupGap, MutTilesOff = MutResultsOff + Button + Pad;
inline constexpr int MutFooterOff = MutTilesOff + MutTileRows * MutTileH + (MutTileRows - 1) * Gap + GroupGap, MutH = MutFooterOff + Button + Pad;
inline constexpr int MutY = sheetTopFor(MutH);
inline constexpr Rect MutSheet{SheetX, MutY, SheetW, MutH};
static_assert(MutH % (2 * Module) == 0 && MutSheet.y - 48 == 568 - MutSheet.b(), "MUTATE centred exactly on grid");
inline constexpr Rect mutMode(int i) { return {sheetCol(1 + 2 * i), MutY + MutModeOff, sheetSpan(2), Button}; }   // MUTATE NEARBY BREED RANDOM
inline constexpr Rect mutTarget(int i) { return {sheetCol(1 + 2 * i), MutY + MutTargetOff, sheetSpan(2), Button}; } // PATCH, MORPH B
inline constexpr Rect MutOption{sheetCol(5), MutY + MutTargetOff, sheetSpan(4), Button};  // PARTNER (BREED) / CATEGORY (RANDOM)
inline constexpr Rect MutStrength{SheetFieldX, MutY + MutStrengthOff, sheetSpan(6), Button};
inline constexpr Rect MutSeed{sheetCol(7), MutY + MutStrengthOff, sheetSpan(2), Button};
inline constexpr int MutKeepCount = 16; // 0..13 = mutate::Section, 14 VOICING, 15 CONTROLS
inline constexpr Rect mutKeep(int i) {
  return i < 14 ? Rect{sheetCol(1 + i % MutLockCols), MutY + MutLockOff + (i / MutLockCols) * Row, ChipW, ChipH}
                : Rect{sheetCol(8), MutY + MutLockOff + (i - 14) * Row, ChipW, ChipH};
}
inline constexpr Rect mutGuard(int i) { return {sheetCol(1 + i), MutY + MutGuardOff, ChipW, ChipH}; }
inline constexpr Rect mutRejected(int i) { return {sheetCol(1 + i), MutY + MutRejectedOff, ChipW, MutRejectedH}; }
inline constexpr Rect MutStrict{SheetFieldX, MutY + MutTestOff, sheetSpan(2), Button};
inline constexpr Rect MutNote{sheetCol(3), MutY + MutTestOff, sheetSpan(2), Button};
inline constexpr Rect MutHold{sheetCol(5), MutY + MutTestOff, sheetSpan(2), Button};
inline constexpr Rect MutResult{SheetFieldX, MutY + MutResultsOff, SheetFieldW, Button};
inline constexpr Rect mutTile(int i) { return {sheetCol(1 + (i % MutTileCols) * MutTileSpan), MutY + MutTilesOff + (i / MutTileCols) * (MutTileH + Gap), sheetSpan(MutTileSpan), MutTileH}; }
inline constexpr Rect mutButton(int i) { return {sheetCol(1 + 2 * i), MutY + MutFooterOff, sheetSpan(2), Button}; } // UNDO CANCEL KEEP... GENERATE
inline constexpr int MutUndo = 0, MutCancel = 1, MutKeepButton = 2, MutGenerate = 3;
} // namespace layout

namespace mutatesheet {
enum class Mode { Mutate, Nearby, Breed, Random };
enum class Target { Patch, MorphB };
inline constexpr const char *ModeNames[] = {"MUTATE", "NEARBY", "BREED", "RANDOM"};
inline constexpr const char *LockNames[] = {"VCO1", "VCO2", "XMOD", "MIXER", "VCF", "DIST", "AMP", "LFO", "EG1", "EG2", "VOICE", "MATRIX", "MORPH", "WAVETABLE"}; // == xs::mutate::Section 0..13
inline constexpr int LockCount = 14;
inline constexpr const char *GuardNames[] = {"SILENT", "CLIPPING", "DC", "NOISE", "HARSH", "TOO NEAR", "TOO FAR"};
inline constexpr int GuardCount = 7;
inline constexpr const char *StrictNames[] = {"STRICT: LOW", "STRICT: MID", "STRICT: HIGH"};
inline constexpr const char *RenderNotes[] = {"NOTE: C1", "NOTE: C2", "NOTE: C3", "NOTE: C4", "NOTE: C5"};
inline constexpr int RenderMidi[] = {24, 36, 48, 60, 72};
inline constexpr double HoldSeconds[] = {.5, 1.5, 3};
inline constexpr int CandidateCount = layout::MutTileCols * layout::MutTileRows; // 8
// Distance words: the same bands as xs::mutate::Candidate::label() (MutateGuard.h).
inline const char *distanceWord(double d) { return d < .15 ? "NEAR" : d < .4 ? "MID" : "FAR"; }
// What a tile shows; the controller keeps the candidate States.
struct Tile { std::array<float, 64> thumb{}; double distance = 0; uint64_t seed = 0; std::string morphBReason; };

struct State {
  std::string from;                 // preset the candidates come from (title bar)
  Mode mode = Mode::Mutate; Target target = Target::Patch;
  int strength = 35;                // percent, 5 % steps
  uint64_t seed = 1; std::string seedText = "1"; bool seedFocused = false; Rect keyboardFocus{};
  bool keepVoicing = true, keepControls = true;
  uint32_t locks = 0;               // bit per Section (LockNames order)
  uint32_t guards = 0x3F;           // bit per GuardNames; TOO FAR off by default
  int strict = 1, render = 2, hold = 1;
  std::string partner, category;    // BREED partner preset, RANDOM category
  std::array<int, GuardCount> rejected{}; bool ran = false; // per-guard rejections of the last run
  int kept = 0, tried = 0;          // RESULT readout
  std::string note;                 // RESULT readout override ("stopped", "time limit", errors)
  std::string actionError;          // apply/restore failed; never silently close the sheet
  bool busy = false;                // generating (GENERATE shows STOP)
  std::vector<Tile> tiles; int selected = -1; int generations = 0;
  std::string keepReason(int i) const {
    return target == Target::MorphB && i >= 0 && i < int(tiles.size()) ? tiles[size_t(i)].morphBReason : std::string{};
  }
  bool canKeep(int i) const { return !busy && i >= 0 && i < int(tiles.size()) && keepReason(i).empty(); }
  void setSeed(uint64_t s) { seed = s; seedText = std::to_string(s); }
  bool optionRow() const { return mode == Mode::Breed || mode == Mode::Random; }
  bool keep(int i) const { return i < LockCount ? ((locks >> i) & 1u) != 0 : i == LockCount ? keepVoicing : keepControls; }
};
inline std::string keepName(int i) { return i < LockCount ? LockNames[i] : i == LockCount ? "VOICING" : "CONTROLS"; }
struct Outcome { enum Kind { None, Redraw, Generate, Stop, Undo, Audition, Keep, Cancel, PartnerMenu, CategoryMenu, TargetChanged } kind = None; int tile = -1; };

inline std::vector<Rect> stops(const State &s) {
  using namespace layout;
  if (s.busy) return {mutButton(MutCancel), mutButton(MutGenerate)};
  std::vector<Rect> out;
  for (int i = 0; i < 4; ++i) out.push_back(mutMode(i));
  out.push_back(mutTarget(0)); out.push_back(mutTarget(1)); if (s.optionRow()) out.push_back(MutOption);
  out.push_back(MutStrength); out.push_back(MutSeed);
  for (int i = 0; i < MutKeepCount; ++i) out.push_back(mutKeep(i));
  for (int i = 0; i < GuardCount; ++i) out.push_back(mutGuard(i));
  out.insert(out.end(), {MutStrict, MutNote, MutHold});
  for (int i = 0; i < int(s.tiles.size()) && i < CandidateCount; ++i) out.push_back(mutTile(i));
  if (s.generations > 1) out.push_back(mutButton(MutUndo));
  out.push_back(mutButton(MutCancel)); if (s.canKeep(s.selected)) out.push_back(mutButton(MutKeepButton));
  out.push_back(mutButton(MutGenerate)); return out;
}
inline void draw(Painter &p, const Palette &c, const State &s) {
  using namespace layout;
  p.dim({0, 0, 992, 568}, .55);
  region(p, c, MutSheet);
  std::string title = std::string(ModeNames[int(s.mode)]) + (s.from.empty() ? std::string() : "  -  FROM: " + s.from);
  sectionBar(p, c, sheetTitle(MutSheet.y), title.c_str());
  auto label = [&](Rect r, const char *t) { p.textOnBaseline(SheetLabelX, r.y + r.h / 2, t, Text11, false, c.dim, Align::Left, SheetLabelW, r.h < Button ? Text9 : Text11); };
  label(mutMode(0), "MODE");
  for (int i = 0; i < 4; ++i) button(p, c, mutMode(i), ModeNames[i], int(s.mode) == i);
  label(mutTarget(0), "INTO");
  button(p, c, mutTarget(0), "PATCH", s.target == Target::Patch); button(p, c, mutTarget(1), "MORPH B", s.target == Target::MorphB);
  if (s.mode == Mode::Breed) dropdown(p, c, MutOption, "PARTNER: " + (s.partner.empty() ? std::string("pick a preset") : s.partner));
  if (s.mode == Mode::Random) dropdown(p, c, MutOption, "CATEGORY: " + (s.category.empty() ? std::string("any") : s.category));
  label(MutStrength, "STRENGTH");
  well(p, c, MutStrength);
  { // amount bar: fill grows from the left inside the well, value centred
    Rect in{MutStrength.x + Gap, MutStrength.y + Gap, MutStrength.w - 2 * Gap, MutStrength.h - 2 * Gap};
    p.fill({in.x, in.y, in.w * s.strength / 100, in.h}, c.accentFill);
    int handle = std::clamp(in.x + in.w * s.strength / 100 - 2, in.x, in.r() - 4);
    p.fill({handle, in.y, 4, in.h}, c.readout);
    p.text(MutStrength.x + MutStrength.w / 2, MutStrength.y + Button / 2, std::to_string(s.strength) + " %", Text11, false, c.text, Align::Center);
  }
  textField(p, c, MutSeed, (s.seedFocused ? "" : "SEED: ") + s.seedText, "SEED", s.seedFocused);
  label(mutKeep(0), "LOCK");
  for (int i = 0; i < MutKeepCount; ++i) chip(p, c, mutKeep(i), keepName(i), s.keep(i));
  label(mutGuard(0), "GUARD");
  for (int i = 0; i < GuardCount; ++i) chip(p, c, mutGuard(i), GuardNames[i], (s.guards >> i) & 1u);
  label(mutRejected(0), "REJECTED"); // read-only: flat 9 px text, on the chip's centre line
  for (int i = 0; i < GuardCount; ++i) {
    auto r = mutRejected(i); bool any = s.ran && s.rejected[size_t(i)] > 0;
    p.text(r.x + r.w / 2, r.y + r.h / 2, s.ran ? std::to_string(s.rejected[size_t(i)]) : std::string("-"), Text9, any, any ? c.text : c.dim, Align::Center);
  }
  label(MutStrict, "TEST");
  char hold[24]; std::snprintf(hold, sizeof hold, "HOLD: %.1f S", HoldSeconds[s.hold]);
  dropdown(p, c, MutStrict, StrictNames[s.strict]); dropdown(p, c, MutNote, RenderNotes[s.render]); dropdown(p, c, MutHold, hold);
  const auto blocked = s.keepReason(s.selected);
  std::string result = s.busy ? "WORKING..." : !s.actionError.empty() ? s.actionError : !blocked.empty() ? blocked : !s.note.empty() ? s.note : s.ran ? std::to_string(s.kept) + " OF " + std::to_string(s.tried) + " KEPT" : "-";
  label(MutResult, "RESULTS"); readout(p, c, MutResult, result, !s.ran && !s.busy && s.note.empty());
  for (int i = 0; i < CandidateCount; ++i) {
    auto r = mutTile(i); well(p, c, r);
    if (i >= int(s.tiles.size())) {
      if (i == 0 && s.tiles.empty()) p.text(r.x + Pad, r.y + r.h / 2, "GENERATE fills these", Text9, false, c.dim, Align::Left, r.w - 2 * Pad);
      continue;
    }
    bool sel = i == s.selected; auto &tile = s.tiles[size_t(i)];
    if (sel) outline(p, r, c.accent);
    // Level envelope (0..1, MutateGuard thumbnail) as 58 bars of 2 px, 44 px tall, 8 px from the
    // top; the caption line (#n left, NEAR/MID/FAR right) is centred 4 px under it, 8 px above the bottom.
    const int base = r.y + Pad + MutThumbH, pitch = (r.w - 2 * Pad) / MutThumbPoints;
    for (int k = 0; k < MutThumbPoints; ++k) {
      float v = std::clamp(tile.thumb[size_t(k * 64 / MutThumbPoints)], 0.f, 1.f);
      int h = std::max(1, int(std::lround(v * MutThumbH)));
      p.fill({r.x + Pad + k * pitch, base - h, pitch, h}, sel ? c.readout : c.accentFill);
    }
    int captionY = r.b() - Pad - Gap;
    p.text(r.x + Pad, captionY, "#" + std::to_string(i + 1), Text9, sel, c.text, Align::Left);
    p.text(r.r() - Pad, captionY, distanceWord(tile.distance), Text9, false, c.dim, Align::Right);
  }
  if (s.generations > 1 && !s.busy) button(p, c, mutButton(MutUndo), "UNDO"); else disabledButton(p, c, mutButton(MutUndo), "UNDO");
  button(p, c, mutButton(MutCancel), "CANCEL");
  if (s.canKeep(s.selected)) button(p, c, mutButton(MutKeepButton), "KEEP..."); else disabledButton(p, c, mutButton(MutKeepButton), "KEEP...");
  primaryButton(p, c, mutButton(MutGenerate), s.busy ? "STOP" : "GENERATE " + std::to_string(CandidateCount));
  if (!s.seedFocused) { auto all = stops(s); if (std::any_of(all.begin(), all.end(), [&](Rect r) { return sameRect(r, s.keyboardFocus); })) focusOutline(p, c, s.keyboardFocus); }
}

inline Outcome click(State &s, int x, int y, bool doubleClick = false) {
  using namespace layout; Outcome redraw{Outcome::Redraw};
  if (!MutSheet.contains(x, y)) return {};
  const bool focusChanged = s.keyboardFocus.w || s.seedFocused;
  const Outcome inactive = focusChanged ? redraw : Outcome{};
  s.keyboardFocus = {};
  if (s.busy) {
    s.seedFocused = false;
    return mutButton(MutGenerate).contains(x, y) ? Outcome{Outcome::Stop} : mutButton(MutCancel).contains(x, y) ? Outcome{Outcome::Cancel} : inactive;
  }
  s.seedFocused = MutSeed.contains(x, y);
  if (s.seedFocused) return redraw;
  for (int i = 0; i < 4; ++i) if (mutMode(i).contains(x, y)) { s.mode = Mode(i); return redraw; }
  for (int i = 0; i < 2; ++i) if (mutTarget(i).contains(x, y)) { if (s.target == Target(i)) return redraw; s.target = Target(i); return {Outcome::TargetChanged, s.selected}; }
  if (s.optionRow() && MutOption.contains(x, y)) return {s.mode == Mode::Breed ? Outcome::PartnerMenu : Outcome::CategoryMenu};
  if (MutStrength.contains(x, y)) { // click position sets the amount, 5 % steps, 5..100
    int inner = MutStrength.w - 2 * Gap; double t = double(x - MutStrength.x - Gap) / inner;
    s.strength = std::clamp(int(std::lround(t * 20)) * 5, 5, 100); return redraw;
  }
  for (int i = 0; i < MutKeepCount; ++i) if (mutKeep(i).contains(x, y)) {
    if (i < LockCount) s.locks ^= 1u << i; else if (i == LockCount) s.keepVoicing = !s.keepVoicing; else s.keepControls = !s.keepControls;
    return redraw;
  }
  for (int i = 0; i < GuardCount; ++i) if (mutGuard(i).contains(x, y)) { s.guards ^= 1u << i; return redraw; }
  if (MutStrict.contains(x, y)) { s.strict = (s.strict + 1) % 3; return redraw; }
  if (MutNote.contains(x, y)) { s.render = (s.render + 1) % 5; return redraw; }
  if (MutHold.contains(x, y)) { s.hold = (s.hold + 1) % 3; return redraw; }
  for (int i = 0; i < CandidateCount; ++i) if (mutTile(i).contains(x, y)) {
    if (i >= int(s.tiles.size())) return inactive;
    s.selected = i; return {doubleClick && s.canKeep(i) ? Outcome::Keep : Outcome::Audition, i};
  }
  if (mutButton(MutGenerate).contains(x, y)) return {Outcome::Generate};
  if (mutButton(MutUndo).contains(x, y)) return s.generations > 1 ? Outcome{Outcome::Undo} : inactive;
  if (mutButton(MutKeepButton).contains(x, y)) return s.canKeep(s.selected) ? Outcome{Outcome::Keep, s.selected} : inactive;
  if (mutButton(MutCancel).contains(x, y)) return {Outcome::Cancel};
  return redraw;
}
// Keys: digits edit the focused seed; Enter generates; Escape cancels (stops while busy);
// Up/Down walk the tiles and audition.
inline Outcome key(State &s, Key k, char32_t ch = 0) {
  Outcome redraw{Outcome::Redraw};
  using namespace layout;
  if (k == Key::Tab || k == Key::BackTab) {
    Rect prior = s.keyboardFocus.w ? s.keyboardFocus : s.seedFocused ? MutSeed : Rect{};
    s.keyboardFocus = nextFocus(stops(s), prior, k == Key::BackTab); s.seedFocused = sameRect(s.keyboardFocus, MutSeed); return redraw;
  }
  if ((k == Key::Enter || (k == Key::Char && ch == U' ')) && s.keyboardFocus.w && !s.seedFocused) {
    Rect r = s.keyboardFocus; auto all = stops(s);
    if (std::none_of(all.begin(), all.end(), [&](Rect x) { return sameRect(x, r); })) { s.keyboardFocus = {}; return redraw; }
    if (sameRect(r, MutStrength)) return redraw;
    auto action = click(s, r.x + r.w / 2, r.y + r.h / 2); s.keyboardFocus = r; return action;
  }
  if (s.busy) return k == Key::Escape ? Outcome{Outcome::Stop} : Outcome{};
  if (sameRect(s.keyboardFocus, MutStrength) && (k == Key::Left || k == Key::Right || k == Key::Up || k == Key::Down)) {
    s.strength = std::clamp(s.strength + ((k == Key::Right || k == Key::Up) ? 5 : -5), 5, 100); return redraw;
  }
  if (k == Key::Escape) { if (s.seedFocused) { s.seedFocused = false; s.seedText = std::to_string(s.seed); return redraw; } return {Outcome::Cancel}; }
  if (k == Key::Enter) { if (s.seedFocused) { s.seedFocused = false; if (s.seedText.empty()) s.setSeed(s.seed); } return {Outcome::Generate}; }
  if (s.seedFocused) {
    if (k == Key::Backspace) { if (s.seedText.empty()) return {}; s.seedText.pop_back(); }
    else if (k == Key::Char && ch >= '0' && ch <= '9' && s.seedText.size() < 10) s.seedText += char(ch);
    else return {};
    s.seed = s.seedText.empty() ? 0 : std::stoull(s.seedText); return redraw;
  }
  if ((k == Key::Up || k == Key::Down) && !s.tiles.empty()) {
    int n = int(s.tiles.size()); s.selected = s.selected < 0 ? (k == Key::Down ? 0 : n - 1) : ((s.selected + (k == Key::Down ? 1 : -1)) % n + n) % n;
    return {Outcome::Audition, s.selected};
  }
  return {};
}
} // namespace mutatesheet
} // namespace xs::presets
