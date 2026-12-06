// GPL-2.0-or-later. MUTATE sheet (MUTATION-DESIGN.md section 6), on the shared sheet grid
// of PresetBrowserLayout.h: 9 columns of 64 on a 68 pitch, column 0 = labels (one per row),
// every control spans whole columns, every row is a label + controls.
// Rows: MODE (4 x 2 columns), INTO (2 x 2), STRENGTH (bar 6 + SEED 2), PARTNER or CATEGORY
// (4, only in BREED / RANDOM), KEEP, LOCK (8 + 6 chips), GUARD (7 chips + STRICT), RENDER
// (NOTE, HOLD), RESULT (readout 8), candidates 2 x 4 tiles of 2 columns, buttons 4 x 2.
// Declared exceptions: the sheet's height follows the mode (the PARTNER/CATEGORY row only
// exists in BREED and RANDOM; the top edge stays put so the controls above never move);
// SEED, STRICT, NOTE and HOLD carry their caption inside the control (setting chips).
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
inline constexpr int MutTileH = 56, MutTileCols = 4, MutTileRows = 2, MutTileSpan = 2;
inline constexpr int mutBodyH(bool optionRow) {
  return SheetTopY + 3 * SheetRowPitch + (optionRow ? SheetRowPitch : 0) + (ChipH + Pad) + (2 * Row - Gap + Pad) + 2 * (ChipH + Pad)
       + (ChipH + Gap) + (MutTileRows * MutTileH + (MutTileRows - 1) * Gap + Pad) + Button + Pad;
}
inline constexpr int MutY = sheetTopFor(mutBodyH(true)); // same top in every mode
inline constexpr int MutModeY = MutY + SheetTopY, MutTargetY = MutModeY + SheetRowPitch, MutStrengthY = MutTargetY + SheetRowPitch;
inline constexpr int MutOptionY = MutStrengthY + SheetRowPitch;
// Rows below STRENGTH move up by one row pitch when there is no PARTNER/CATEGORY row.
struct MutRows { int keep, lock, guard, render, result, tiles, footer, bottom; };
inline constexpr MutRows mutRows(bool optionRow) {
  int keep = MutOptionY + (optionRow ? SheetRowPitch : 0), lock = keep + ChipH + Pad, guard = lock + 2 * Row - Gap + Pad;
  int render = guard + ChipH + Pad, result = render + ChipH + Pad, tiles = result + ChipH + Gap;
  int footer = tiles + MutTileRows * MutTileH + (MutTileRows - 1) * Gap + Pad;
  return {keep, lock, guard, render, result, tiles, footer, footer + Button + Pad};
}
inline constexpr Rect mutSheet(bool optionRow) { return {SheetX, MutY, SheetW, mutRows(optionRow).bottom - MutY}; }
inline constexpr Rect mutMode(int i) { return {sheetCol(1 + 2 * i), MutModeY, sheetSpan(2), Button}; }   // MUTATE NEARBY BREED RANDOM
inline constexpr Rect mutTarget(int i) { return {sheetCol(1 + 2 * i), MutTargetY, sheetSpan(2), Button}; } // PATCH, MORPH B
inline constexpr Rect MutStrength{SheetFieldX, MutStrengthY, sheetSpan(6), Button};
inline constexpr Rect MutSeed{sheetCol(7), MutStrengthY, sheetSpan(2), Button};
inline constexpr Rect MutOption{SheetFieldX, MutOptionY, sheetSpan(4), Button};               // PARTNER (BREED) / CATEGORY (RANDOM)
inline constexpr Rect mutKeep(bool o, int i) { return {sheetCol(1 + i), mutRows(o).keep, ChipW, ChipH}; } // VOICING CONTROLS TAGS
inline constexpr Rect mutLock(bool o, int i) { return {sheetCol(1 + i % SheetChips), mutRows(o).lock + (i / SheetChips) * Row, ChipW, ChipH}; }
inline constexpr Rect mutGuard(bool o, int i) { return {sheetCol(1 + i), mutRows(o).guard, ChipW, ChipH}; } // 0..6 guards, 7 = STRICT
inline constexpr Rect mutRender(bool o, int i) { return {sheetCol(1 + i), mutRows(o).render, ChipW, ChipH}; } // NOTE, HOLD
inline constexpr Rect mutResult(bool o) { return {SheetFieldX, mutRows(o).result, SheetFieldW, ChipH}; }
inline constexpr Rect mutTile(bool o, int i) { return {sheetCol(1 + (i % MutTileCols) * MutTileSpan), mutRows(o).tiles + (i / MutTileCols) * (MutTileH + Gap), sheetSpan(MutTileSpan), MutTileH}; }
inline constexpr Rect mutButton(bool o, int i) { return {sheetCol(1 + 2 * i), mutRows(o).footer, sheetSpan(2), Button}; } // GENERATE UNDO KEEP... CANCEL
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
inline constexpr const char *RenderNotes[] = {"NOTE: C1", "NOTE: C2", "NOTE: C3", "NOTE: C4", "NOTE: C5"};
inline constexpr int RenderMidi[] = {24, 36, 48, 60, 72};
inline constexpr double HoldSeconds[] = {.5, 1.5, 3};
inline constexpr int CandidateCount = layout::MutTileCols * layout::MutTileRows; // 8
// Distance words: the same bands as xs::mutate::Candidate::label() (MutateGuard.h).
inline const char *distanceWord(double d) { return d < .15 ? "NEAR" : d < .4 ? "MID" : "FAR"; }
// What a tile shows; the controller keeps the candidate States.
struct Tile { std::array<float, 64> thumb{}; double distance = 0; uint64_t seed = 0; };

struct State {
  std::string from;                 // preset the candidates come from (title bar)
  Mode mode = Mode::Mutate; Target target = Target::Patch;
  int strength = 35;                // percent, 5 % steps
  uint64_t seed = 1; std::string seedText = "1"; bool seedFocused = false;
  bool keepVoicing = true, keepControls = true, keepTags = false;
  uint32_t locks = 0;               // bit per Section (LockNames order)
  uint32_t guards = 0x3F;           // bit per GuardNames; TOO FAR off by default
  int strict = 1, render = 2, hold = 1;
  std::string partner, category;    // BREED partner preset, RANDOM category
  std::string summary;              // RESULT readout, e.g. "8 kept of 16 tried: 3 harsh, 4 too close"
  bool busy = false;                // generating (GENERATE shows STOP)
  std::vector<Tile> tiles; int selected = -1; int generations = 0;
  void setSeed(uint64_t s) { seed = s; seedText = std::to_string(s); }
  bool optionRow() const { return mode == Mode::Breed || mode == Mode::Random; }
};
struct Outcome { enum Kind { None, Redraw, Generate, Stop, Undo, Audition, Keep, Cancel, PartnerMenu, CategoryMenu } kind = None; int tile = -1; };

inline void draw(Painter &p, const Palette &c, const State &s) {
  using namespace layout;
  const bool o = s.optionRow(); const Rect sheet = mutSheet(o);
  p.dim({0, 0, 992, 568}, .55);
  region(p, c, sheet);
  std::string title = s.from.empty() ? std::string("MUTATE") : "MUTATE  -  FROM: " + s.from;
  sectionBar(p, c, sheetTitle(sheet.y), title.c_str());
  auto label = [&](Rect r, const char *t) { p.text(SheetLabelX, r.y + r.h / 2, t, Text11, false, c.dim, Align::Left, SheetLabelW); };
  label(mutMode(0), "MODE");
  for (int i = 0; i < 4; ++i) button(p, c, mutMode(i), ModeNames[i], int(s.mode) == i);
  label(mutTarget(0), "INTO");
  button(p, c, mutTarget(0), "PATCH", s.target == Target::Patch); button(p, c, mutTarget(1), "MORPH B", s.target == Target::MorphB);
  label(MutStrength, "STRENGTH");
  well(p, c, MutStrength);
  { // amount bar: fill grows from the left inside the well, value centred
    Rect in{MutStrength.x + Gap, MutStrength.y + Gap, MutStrength.w - 2 * Gap, MutStrength.h - 2 * Gap};
    p.fill({in.x, in.y, in.w * s.strength / 100, in.h}, c.accentFill);
    p.text(MutStrength.x + MutStrength.w / 2, MutStrength.y + Button / 2, std::to_string(s.strength) + " %", Text11, false, c.text, Align::Center);
  }
  textField(p, c, MutSeed, (s.seedFocused ? "" : "SEED ") + s.seedText, "SEED", s.seedFocused);
  if (s.mode == Mode::Breed) { label(MutOption, "PARTNER"); dropdown(p, c, MutOption, s.partner.empty() ? "Pick a preset..." : s.partner); }
  if (s.mode == Mode::Random) { label(MutOption, "CATEGORY"); dropdown(p, c, MutOption, s.category.empty() ? "Any" : s.category); }
  label(mutKeep(o, 0), "KEEP");
  chip(p, c, mutKeep(o, 0), "VOICING", s.keepVoicing); chip(p, c, mutKeep(o, 1), "CONTROLS", s.keepControls); chip(p, c, mutKeep(o, 2), "TAGS", s.keepTags);
  label(mutLock(o, 0), "LOCK");
  for (int i = 0; i < LockCount; ++i) chip(p, c, mutLock(o, i), LockNames[i], (s.locks >> i) & 1u);
  label(mutGuard(o, 0), "GUARD");
  for (int i = 0; i < GuardCount; ++i) chip(p, c, mutGuard(o, i), GuardNames[i], (s.guards >> i) & 1u);
  chip(p, c, mutGuard(o, GuardCount), StrictNames[s.strict], false);
  label(mutRender(o, 0), "RENDER");
  char t[24]; std::snprintf(t, sizeof t, "HOLD: %.1f S", HoldSeconds[s.hold]);
  chip(p, c, mutRender(o, 0), RenderNotes[s.render], false); chip(p, c, mutRender(o, 1), t, false);
  const Rect result = mutResult(o); label(result, "RESULT"); well(p, c, result);
  std::string readout = s.busy ? "generating..." : !s.summary.empty() ? s.summary : "GENERATE, then click a result to hear it; double-click keeps it";
  p.text(result.x + Pad, result.y + ChipH / 2, readout, Text9, false, s.summary.empty() && !s.busy ? c.dim : c.readout, Align::Left, result.w - 2 * Pad);
  for (int i = 0; i < CandidateCount; ++i) {
    auto r = mutTile(o, i); well(p, c, r);
    if (i >= int(s.tiles.size())) continue;
    bool sel = i == s.selected; auto &tile = s.tiles[size_t(i)];
    if (sel) { p.fill({r.x, r.y, r.w, 1}, c.accent); p.fill({r.x, r.b() - 1, r.w, 1}, c.accent); p.fill({r.x, r.y, 1, r.h}, c.accent); p.fill({r.r() - 1, r.y, 1, r.h}, c.accent); }
    // Level envelope (0..1, MutateGuard thumbnail): one column per pixel from the baseline up,
    // 32 px tall inside a pad; the caption line sits under it.
    const int base = r.y + Pad + 32, inner = r.w - 2 * Pad;
    for (int x = 0; x < inner; ++x) {
      float v = std::clamp(tile.thumb[size_t(std::min(63, x * 64 / inner))], 0.f, 1.f);
      int h = std::max(1, int(std::lround(v * 32)));
      p.fill({r.x + Pad + x, base - h, 1, h}, sel ? c.readout : c.accentFill);
    }
    p.text(r.x + Pad, r.b() - Pad, "#" + std::to_string(i + 1), Text9, sel, c.text, Align::Left);
    p.text(r.r() - Pad, r.b() - Pad, distanceWord(tile.distance), Text9, false, c.dim, Align::Right);
  }
  button(p, c, mutButton(o, 0), s.busy ? "STOP" : "GENERATE " + std::to_string(CandidateCount), true);
  button(p, c, mutButton(o, 1), "UNDO"); button(p, c, mutButton(o, 2), "KEEP..."); button(p, c, mutButton(o, 3), "CANCEL");
}

inline Outcome click(State &s, int x, int y, bool doubleClick = false) {
  using namespace layout; Outcome redraw{Outcome::Redraw};
  const bool o = s.optionRow();
  if (!mutSheet(o).contains(x, y)) return {};
  if (s.busy) return mutButton(o, 0).contains(x, y) ? Outcome{Outcome::Stop} : mutButton(o, 3).contains(x, y) ? Outcome{Outcome::Cancel} : Outcome{};
  s.seedFocused = MutSeed.contains(x, y);
  if (s.seedFocused) return redraw;
  for (int i = 0; i < 4; ++i) if (mutMode(i).contains(x, y)) { s.mode = Mode(i); return redraw; }
  for (int i = 0; i < 2; ++i) if (mutTarget(i).contains(x, y)) { s.target = Target(i); return redraw; }
  if (MutStrength.contains(x, y)) { // click position sets the amount, 5 % steps, 5..100
    int inner = MutStrength.w - 2 * Gap; double t = double(x - MutStrength.x - Gap) / inner;
    s.strength = std::clamp(int(std::lround(t * 20)) * 5, 5, 100); return redraw;
  }
  if (o && MutOption.contains(x, y)) return {s.mode == Mode::Breed ? Outcome::PartnerMenu : Outcome::CategoryMenu};
  bool *keeps[] = {&s.keepVoicing, &s.keepControls, &s.keepTags};
  for (int i = 0; i < 3; ++i) if (mutKeep(o, i).contains(x, y)) { *keeps[i] = !*keeps[i]; return redraw; }
  for (int i = 0; i < LockCount; ++i) if (mutLock(o, i).contains(x, y)) { s.locks ^= 1u << i; return redraw; }
  for (int i = 0; i < GuardCount; ++i) if (mutGuard(o, i).contains(x, y)) { s.guards ^= 1u << i; return redraw; }
  if (mutGuard(o, GuardCount).contains(x, y)) { s.strict = (s.strict + 1) % 3; return redraw; }
  if (mutRender(o, 0).contains(x, y)) { s.render = (s.render + 1) % 5; return redraw; }
  if (mutRender(o, 1).contains(x, y)) { s.hold = (s.hold + 1) % 3; return redraw; }
  for (int i = 0; i < CandidateCount; ++i) if (mutTile(o, i).contains(x, y)) {
    if (i >= int(s.tiles.size())) return {};
    s.selected = i; return {doubleClick ? Outcome::Keep : Outcome::Audition, i};
  }
  if (mutButton(o, 0).contains(x, y)) return {Outcome::Generate};
  if (mutButton(o, 1).contains(x, y)) return s.generations > 1 ? Outcome{Outcome::Undo} : Outcome{};
  if (mutButton(o, 2).contains(x, y)) return s.selected >= 0 ? Outcome{Outcome::Keep, s.selected} : Outcome{};
  if (mutButton(o, 3).contains(x, y)) return {Outcome::Cancel};
  return redraw;
}
// Keys: digits edit the focused seed; Enter generates; Escape cancels (stops while busy);
// Up/Down walk the tiles and audition.
inline Outcome key(State &s, Key k, char32_t ch = 0) {
  Outcome redraw{Outcome::Redraw};
  if (s.busy) return k == Key::Escape ? Outcome{Outcome::Stop} : Outcome{};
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
