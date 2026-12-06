// GPL-2.0-or-later. MUTATE sheet (MUTATION-DESIGN.md section 6, mockup mutate-sheet@2x.png):
// mode, strength + seed, partner/category, KEEP and LOCK chips, GUARD chips with strictness,
// render note and time, 7 candidate tiles, GENERATE / UNDO / KEEP... / CANCEL.
// Same frame and grid as the save sheet: x 208, width 576, 80 px labels, 7 chip columns of
// 64 on a 68 pitch. Declared exceptions: GENERATE spans 2 columns; footer buttons are 104.
// Windows-free view + input; the engine side (xs::mutate, MutateGuard.h) arrives via the
// editor, which turns outcomes into generate()/audition/keep calls.
#pragma once
#include "PresetBrowserView.h" // Painter, widgets, Key, save-sheet grid
#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
namespace xs::presets {
namespace layout {
inline constexpr int MutX = SheetX, MutW = SheetW, MutLabelX = SheetLabelX, MutFieldX = SheetFieldX, MutFieldW = SheetFieldW;
inline constexpr int MutTileH = 48;
inline constexpr int MutH = 4 + Bar + Pad + (Button + Pad) * 3 + (Row - Gap + Pad) + (2 * Row - Gap) + Pad + (2 * Row - Gap) + Pad + Bar + Gap + MutTileH + Pad + Button + Pad;
inline constexpr int MutY = (48 + 568 - MutH) / 2 / Module * Module;
inline constexpr int mutCol(int c) { return MutFieldX + c * ChipPitchX; }
inline constexpr int mutSpan(int n) { return n * ChipW + (n - 1) * Gap; }
inline constexpr int MutModeY = MutY + 4 + Bar + Pad, MutStrengthY = MutModeY + Button + Pad, MutPartnerY = MutStrengthY + Button + Pad;
inline constexpr int MutKeepY = MutPartnerY + Button + Pad, MutLockY = MutKeepY + Row - Gap + Pad, MutGuardY = MutLockY + 2 * Row - Gap + Pad;
inline constexpr int MutCandBarY = MutGuardY + 2 * Row - Gap + Pad, MutTileY = MutCandBarY + Bar + Gap, MutFooterY = MutTileY + MutTileH + Pad;
inline constexpr Rect MutSheet{MutX, MutY, MutW, MutH};
inline constexpr Rect mutMode(int i) { return {mutCol(i), MutModeY, ChipW, Button}; }      // 0..3 MUTATE NEARBY BREED RANDOM
inline constexpr Rect mutTarget(int i) { return {mutCol(5 + i), MutModeY, ChipW, Button}; } // 0 PATCH, 1 MORPH B
inline constexpr Rect MutStrength{MutFieldX, MutStrengthY, mutSpan(4), Button};
inline constexpr Rect MutSeed{mutCol(5), MutStrengthY, mutSpan(2), Button};
inline constexpr Rect MutPartner{MutFieldX, MutPartnerY, SheetHalf, Button};
inline constexpr Rect MutCategory{SheetRightFieldX, MutPartnerY, SheetHalf, Button};
inline constexpr Rect mutKeep(int i) { return {mutCol(i), MutKeepY, ChipW, ChipH}; }       // VOICING CONTROLS TAGS
inline constexpr Rect mutLock(int i) { return {mutCol(i % 7), MutLockY + (i / 7) * Row, ChipW, ChipH}; }
inline constexpr Rect mutGuard(int i) { return {mutCol(i), MutGuardY, ChipW, ChipH}; }
inline constexpr Rect mutSetting(int i) { return {mutCol(i), MutGuardY + Row, ChipW, ChipH}; } // STRICT RENDER TIME
inline constexpr Rect mutTile(int i) { return {mutCol(i), MutTileY, ChipW, MutTileH}; }
inline constexpr Rect MutGenerate{MutFieldX, MutFooterY, mutSpan(2), Button};
inline constexpr Rect mutFooter(int fromRight) { return {MutSheet.r() - Pad - HeaderButtonW - fromRight * (HeaderButtonW + Pad), MutFooterY, HeaderButtonW, Button}; }
inline constexpr Rect MutCancel = mutFooter(0), MutKeep = mutFooter(1), MutUndo = mutFooter(2);
} // namespace layout

namespace mutatesheet {
enum class Mode { Mutate, Nearby, Breed, Random };
enum class Target { Patch, MorphB };
inline constexpr const char *ModeNames[] = {"MUTATE", "NEARBY", "BREED", "RANDOM"};
inline constexpr const char *LockNames[] = {"VCO1", "VCO2", "XMOD", "MIXER", "VCF", "DIST", "AMP", "LFO", "EG1", "EG2", "VOICE", "MATRIX", "MORPH", "WAVETABLE"}; // == xs::mutate::Section 0..13
inline constexpr int LockCount = 14;
inline constexpr const char *GuardNames[] = {"SILENT", "CLIPPING", "DC", "NOISE ONLY", "HARSH", "TOO CLOSE", "TOO FAR"};
inline constexpr int GuardCount = 7;
inline constexpr const char *StrictNames[] = {"STRICT: LOW", "STRICT: MID", "STRICT: HIGH"};
inline constexpr const char *RenderNotes[] = {"RENDER: C1", "RENDER: C2", "RENDER: C3", "RENDER: C4", "RENDER: C5"};
inline constexpr int RenderMidi[] = {24, 36, 48, 60, 72};
inline constexpr double RenderSeconds[] = {.5, 1.5, 3};
inline constexpr int CandidateCount = 7;
// What a tile shows; the editor keeps the candidate States (MutateGuard.h Candidate).
struct Tile { std::array<float, 64> thumb{}; double distance = 0; uint64_t seed = 0; };
inline const char *distanceWord(double d) { return d < .33 ? "near" : d < .66 ? "mid" : "far"; }

struct State {
  std::string from;                 // preset the candidates come from (title bar)
  Mode mode = Mode::Mutate; Target target = Target::Patch;
  int strength = 35;                // percent, 5 % steps
  uint64_t seed = 1; std::string seedText = "1"; bool seedFocused = false;
  bool keepVoicing = true, keepControls = true, keepTags = false;
  uint32_t locks = 0;               // bit per Section (LockNames order)
  uint32_t guards = 0x3F;           // bit per GuardNames; TOO FAR off by default
  int strict = 1, render = 2, time = 1;
  std::string partner, category;    // BREED partner preset, RANDOM category
  std::string summary;              // "rejected 9 of 16 tries (...)"
  std::vector<Tile> tiles; int selected = -1; int generations = 0;
  void setSeed(uint64_t s) { seed = s; seedText = std::to_string(s); }
};
struct Outcome { enum Kind { None, Redraw, Generate, Undo, Audition, Keep, Cancel, PartnerMenu, CategoryMenu } kind = None; int tile = -1; };

inline void draw(Painter &p, const Palette &c, const State &s) {
  using namespace layout;
  p.dim({0, 0, 992, 568}, .55);
  region(p, c, MutSheet);
  sectionBar(p, c, {MutX + Pad, MutY + 4, MutW - 2 * Pad, Bar}, s.from.empty() ? "MUTATE" : ("MUTATE  -  FROM: " + s.from).c_str());
  auto label = [&](int y, int h, const char *t) { p.text(MutLabelX, y + h / 2, t, Text11, false, c.dim, Align::Left); };
  label(MutModeY, Button, "MODE");
  for (int i = 0; i < 4; ++i) button(p, c, mutMode(i), ModeNames[i], int(s.mode) == i);
  p.text(mutCol(4), MutModeY + Button / 2, "into:", Text9, false, c.dim, Align::Left);
  button(p, c, mutTarget(0), "PATCH", s.target == Target::Patch); button(p, c, mutTarget(1), "MORPH B", s.target == Target::MorphB);
  label(MutStrengthY, Button, "STRENGTH");
  well(p, c, MutStrength); p.text(MutStrength.x + MutStrength.w / 2, MutStrength.y + Button / 2 - 2, std::to_string(s.strength) + " %", Text11, false, c.text, Align::Center);
  p.fill({MutStrength.x + 2 * Gap, MutStrength.b() - 2 * Gap, (MutStrength.w - 4 * Gap) * s.strength / 100, 3}, c.accent);
  p.text(mutCol(4), MutStrengthY + Button / 2, "seed:", Text9, false, c.dim, Align::Left);
  textField(p, c, MutSeed, s.seedText, "", s.seedFocused);
  label(MutPartnerY, Button, "PARTNER"); dropdown(p, c, MutPartner, s.mode == Mode::Breed ? (s.partner.empty() ? "Pick a preset" : s.partner) : "(BREED only)");
  p.text(MutPartner.r() + Pad, MutPartnerY + Button / 2, "CATEGORY", Text11, false, c.dim, Align::Left);
  dropdown(p, c, MutCategory, s.mode == Mode::Random ? (s.category.empty() ? "Any" : s.category) : "(RANDOM only)");
  label(MutKeepY, ChipH, "KEEP");
  chip(p, c, mutKeep(0), "VOICING", s.keepVoicing); chip(p, c, mutKeep(1), "CONTROLS", s.keepControls); chip(p, c, mutKeep(2), "TAGS", s.keepTags);
  p.text(mutCol(3), MutKeepY + ChipH / 2, "pitch and volume are always kept", Text9, false, c.dim, Align::Left);
  label(MutLockY, ChipH, "LOCK");
  for (int i = 0; i < LockCount; ++i) chip(p, c, mutLock(i), LockNames[i], (s.locks >> i) & 1u);
  label(MutGuardY, ChipH, "GUARD");
  for (int i = 0; i < GuardCount; ++i) chip(p, c, mutGuard(i), GuardNames[i], (s.guards >> i) & 1u);
  char t[16]; std::snprintf(t, sizeof t, "%.1f s", RenderSeconds[s.time]);
  chip(p, c, mutSetting(0), StrictNames[s.strict], false); chip(p, c, mutSetting(1), RenderNotes[s.render], false); chip(p, c, mutSetting(2), t, false);
  p.text(mutCol(3), MutGuardY + Row + ChipH / 2, s.summary, Text9, false, c.dim, Align::Left, MutSheet.r() - Pad - mutCol(3));
  sectionBar(p, c, {MutFieldX, MutCandBarY, MutFieldW, Bar}, "CANDIDATES  -  CLICK TO AUDITION, DOUBLE-CLICK TO KEEP");
  for (int i = 0; i < CandidateCount; ++i) {
    auto r = mutTile(i); well(p, c, r);
    if (i >= int(s.tiles.size())) continue;
    bool sel = i == s.selected; auto &tile = s.tiles[size_t(i)];
    if (sel) { p.fill({r.x, r.y, r.w, 1}, c.accent); p.fill({r.x, r.b() - 1, r.w, 1}, c.accent); p.fill({r.x, r.y, 1, r.h}, c.accent); p.fill({r.r() - 1, r.y, 1, r.h}, c.accent); }
    // Waveform: one column per pixel, joined to the previous sample (no gaps), 8 px each way from y+18.
    int cy = r.y + 18, last = cy - int(std::lround(tile.thumb[0] * 8));
    for (int x = 0; x < r.w - 2 * Gap; ++x) {
      float v = tile.thumb[size_t(std::min(63, x * 64 / (r.w - 2 * Gap)))]; v = std::clamp(v, -1.f, 1.f);
      int y = cy - int(std::lround(v * 8)), top = std::min(y, last), h = std::abs(y - last) + 1;
      p.fill({r.x + Gap + x, top, 1, h}, sel ? c.readout : c.accentFill); last = y;
    }
    p.text(r.x + r.w / 2, r.y + 34, "#" + std::to_string(i + 1), Text9, sel, c.text, Align::Center);
    p.text(r.x + r.w / 2, r.y + 43, distanceWord(tile.distance), Text9, false, c.dim, Align::Center);
  }
  button(p, c, MutGenerate, "GENERATE " + std::to_string(CandidateCount), true);
  button(p, c, MutUndo, s.generations > 1 ? "UNDO" : "UNDO", false);
  button(p, c, MutKeep, "KEEP..."); button(p, c, MutCancel, "CANCEL");
}

inline Outcome click(State &s, int x, int y, bool doubleClick = false) {
  using namespace layout; Outcome redraw{Outcome::Redraw};
  if (!MutSheet.contains(x, y)) return {};
  s.seedFocused = MutSeed.contains(x, y);
  if (s.seedFocused) return redraw;
  for (int i = 0; i < 4; ++i) if (mutMode(i).contains(x, y)) { s.mode = Mode(i); return redraw; }
  for (int i = 0; i < 2; ++i) if (mutTarget(i).contains(x, y)) { s.target = Target(i); return redraw; }
  if (MutStrength.contains(x, y)) { // click position sets the amount, 5 % steps, 5..100
    int inner = MutStrength.w - 4 * Gap; double t = double(x - MutStrength.x - 2 * Gap) / inner;
    s.strength = std::clamp(int(std::lround(t * 20)) * 5, 5, 100); return redraw;
  }
  if (MutPartner.contains(x, y)) return s.mode == Mode::Breed ? Outcome{Outcome::PartnerMenu} : Outcome{};
  if (MutCategory.contains(x, y)) return s.mode == Mode::Random ? Outcome{Outcome::CategoryMenu} : Outcome{};
  bool *keeps[] = {&s.keepVoicing, &s.keepControls, &s.keepTags};
  for (int i = 0; i < 3; ++i) if (mutKeep(i).contains(x, y)) { *keeps[i] = !*keeps[i]; return redraw; }
  for (int i = 0; i < LockCount; ++i) if (mutLock(i).contains(x, y)) { s.locks ^= 1u << i; return redraw; }
  for (int i = 0; i < GuardCount; ++i) if (mutGuard(i).contains(x, y)) { s.guards ^= 1u << i; return redraw; }
  if (mutSetting(0).contains(x, y)) { s.strict = (s.strict + 1) % 3; return redraw; }
  if (mutSetting(1).contains(x, y)) { s.render = (s.render + 1) % 5; return redraw; }
  if (mutSetting(2).contains(x, y)) { s.time = (s.time + 1) % 3; return redraw; }
  for (int i = 0; i < CandidateCount; ++i) if (mutTile(i).contains(x, y)) {
    if (i >= int(s.tiles.size())) return {};
    s.selected = i; return {doubleClick ? Outcome::Keep : Outcome::Audition, i};
  }
  if (MutGenerate.contains(x, y)) return {Outcome::Generate};
  if (MutUndo.contains(x, y)) return s.generations > 1 ? Outcome{Outcome::Undo} : Outcome{};
  if (MutKeep.contains(x, y)) return s.selected >= 0 ? Outcome{Outcome::Keep, s.selected} : Outcome{};
  if (MutCancel.contains(x, y)) return {Outcome::Cancel};
  return redraw;
}
// Keys: digits edit the focused seed; Enter generates; Escape cancels; Left/Right (Up/Down)
// walk the tiles and audition.
inline Outcome key(State &s, Key k, char32_t ch = 0) {
  Outcome redraw{Outcome::Redraw};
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
