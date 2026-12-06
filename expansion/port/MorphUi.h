// GPL-2.0-or-later. MORPH editor geometry, colours and names (design section 5, section 9).
// Every bound derives from inherited rulers (matrixGrid, vcfTabs, lfoTabs,
// UiGeometry header buttons, the knob tick ring); new constants are listed and
// asserted here so painting and hit testing share one definition.
#pragma once
#include "Layout.h"
#include "UiGeometry.h"
#include "Theme.h"
#include "Morph.h"
#include <cstdio>
namespace xs::morphUi {
// Header chip: same size and gap as LOAD/SAVE PATCH, left of the preset arrows. Window coordinates.
inline constexpr Bounds Chip{ui::PresetPrevious.x - ui::HeaderGap - ui::LoadPatch.w, 16, ui::LoadPatch.w, 24};
// Chip label uses the LOAD/SAVE text band (y+4, h16) in every state. Under it, between the text band and the
// bottom bevel, the chip's own small track: 1 px bar centred in 3 px ticks and live marker (y+20..22, bar y+21).
// Declared: the chip track is the page track scaled to the 3 px left between text band and bevel.
inline constexpr int ChipTextY = 4, ChipTextH = 16, ChipTrackY = ChipTextY + ChipTextH, ChipTrackH = 1, ChipMarkH = 3, ChipInset = 8;
// MATRIX | MORPH tabs over the NOW column (two halves of it, vcfTabs Y/height/gap, same look as the VCF A|B tabs).
// Declared exception: the tab bottom (vcfTabs height) leaves 1 px above the column labels instead of HeaderClearance.
inline constexpr int TabGap = vcfTabs::bounds(1).x - vcfTabs::bounds(0).x - vcfTabs::Width, TabW = (matrixGrid::FieldWidth[2] - TabGap) / 2;
inline constexpr int TabRight = matrixGrid::HalfWidth + matrixGrid::FieldX[2] + matrixGrid::FieldWidth[2];
constexpr Bounds tab(int i) { return {TabRight - (2 - i) * TabW - (1 - i) * TabGap, MiddleRowBottom + vcfTabs::Y, TabW, vcfTabs::Height}; }
constexpr Bounds tabHit(int i) { auto b = tab(i); return {b.x - 2, b.y - 2, b.w + 4, b.h + 4}; }
// MORPH page: matrix columns and rows, both halves.
constexpr Bounds field(int half, int column, int row) {
  return {half * matrixGrid::HalfWidth + matrixGrid::FieldX[column], matrixGrid::row(row), matrixGrid::FieldWidth[column], moduleGrid::SelectorHeight};
}
// Host parameters on the MORPH page (left half), driven by the generic select/drag code.
// The last two (Y source, Y position) exist only in VECTOR XY; they take row 5 beside a short status.
inline std::array<Control, 10> controls() {
  auto c = [](int id, int column, int row, ControlKind kind) { auto b = field(0, column, row); return Control{id, b.x, b.y, b.w, "", kind}; };
  return {c(MorphSource, 0, 0, ControlKind::Selector), c(MorphPosition, 2, 0, ControlKind::Amount), c(MorphDepth, 0, 1, ControlKind::Amount),
          c(MorphCurve, 0, 2, ControlKind::Selector), c(MorphSnapshots, 1, 2, ControlKind::Selector), c(MorphGlide, 2, 2, ControlKind::Amount),
          c(MorphSwitch, 0, 3, ControlKind::Selector), c(MorphImpulse, 0, 4, ControlKind::Selector),
          c(MorphYSource, 0, 5, ControlKind::Selector), c(MorphYPosition, 2, 5, ControlKind::Amount)};
}
inline constexpr int SubW = 53, SubGap = lfoTabs::Gap; // four sub-buttons inside the 218 column
constexpr Bounds sub(int k, int row) { return {matrixGrid::FieldX[1] + k * (SubW + SubGap), matrixGrid::row(row), SubW, moduleGrid::SelectorHeight}; }
constexpr Bounds status() { return {matrixGrid::FieldX[0], matrixGrid::row(5), matrixGrid::FieldX[2] + matrixGrid::FieldWidth[2] - matrixGrid::FieldX[0], moduleGrid::SelectorHeight}; }
// Scroll bar: in the right padding, one SelectorHeight-to-RowStep gap right of the column edge; wheel-only (declared).
// It stops ScrollEndGap above the last row's bottom so it clears the panel's corner screw (x 983..989, y from 511).
inline constexpr int ListRows = 6, ScrollW = 3, ScrollX = TabRight + (matrixGrid::RowStep - moduleGrid::SelectorHeight), ScrollEndGap = 2, ScrollThumbMin = 8, TrackInset = 8;
// One track token set for the page track, the XY tracks and the parameter list rows. Even sizes centre exactly
// in the 18 px wells (mid = y + 9): bar y+8..9, ticks y+5..12, live marker y+6..11.
// Tick colours: page ticks mark the snapshot points (text colour); list ticks show A (grey) and whether B/C/D
// hold their own value (accent) or inherit (text colour).
// Declared: MORPH keeps the MATRIX page's columns, gutters included, so nothing jumps when switching tabs.
inline constexpr int TrackH = 2, TickH = 8, LiveW = 3, LiveH = 6, AmountBarY = 14, AmountBarH = 3, AmountBarInset = 5, NeedleInner = 3, NeedleOuter = 13, // face amount() bar band and knob needle (inherited values)
   TextInset = selector::TextLeftPadding; // the selector text padding, for every MORPH well
// VECTOR XY tracks: X over the A/B sub-buttons, Y over C/D (same column edges as the rows below).
// Axis letter at TrackInset, track from 3 x TrackInset to TrackInset before the right edge.
inline constexpr int AxisW = TrackInset;
constexpr Bounds axisTrack(int axis, int row) { return {sub(2 * axis, row).x, matrixGrid::row(row), 2 * SubW + SubGap, moduleGrid::SelectorHeight}; }
static_assert(axisTrack(1, 0).x + axisTrack(1, 0).w == matrixGrid::FieldX[1] + matrixGrid::FieldWidth[1], "Y track ends on the column edge");
// Knob ring: the existing tick ring (Editor.cpp knob(): centre x+15, radius 21).
// Declared exceptions (eurythmy review 2026-12-06):
// - Column 2 ("MORPH") holds the morph itself (position, glide) and the whole-set actions DONE, VARY and BAKE.
// - LINEAR / HOLD A / A > B > C are cycle selectors drawn like the face's other cycle selectors (VCF Type, Slope).
// - Amount fields keep the face-wide amount() text band (y+1, h14).
// - The EDIT frame (EditFrame px, accent) is drawn over the outer panel bevels on purpose: the whole face is in EDIT.
// - Position fields fill their bar in the morph colour (they show the morph itself); depth and glide use the theme blue.
// - Status strings separate fields with three spaces, the face's readout gap.
// - VECTOR XY puts Y SOURCE / Y POSITION on row 5 (the status shrinks to the snapshot column), axis letters mark both.
// Ring sizes are fractional on purpose: GDI+ anti-aliased dots sized to the knob tick ring (declared).
inline constexpr double Ring = 21, RingStroke = 2, LiveDot = 2.8, SnapRing = 2.6, TickDot = 1.4;
inline constexpr int EditFrame = 2, TagSize = 6;
static_assert(Chip.x == 395 && Chip.y == ui::LoadPatch.y && Chip.h == ui::LoadPatch.h, "chip derives from the header buttons");
static_assert(TabRight == 980 && tab(0).x == matrixGrid::HalfWidth + matrixGrid::FieldX[2] && tab(1).x + TabW == TabRight, "tabs fill the NOW column");
static_assert(ScrollX == 982, "scroll bar position");
static_assert(ChipTrackY + ChipMarkH <= Chip.h - 1 && ChipTrackY >= ChipTextY + ChipTextH, "chip track between text band and bevel");
static_assert((ChipMarkH - ChipTrackH) % 2 == 0 && moduleGrid::SelectorHeight % 2 == 0 && TrackH % 2 == 0 && TickH % 2 == 0 && LiveH % 2 == 0, "tracks centre exactly");
static_assert(4 * SubW + 3 * SubGap == matrixGrid::FieldWidth[1], "sub-buttons fill the 218 column exactly");
static_assert(status().w == 454 && matrixGrid::row(5) + moduleGrid::SelectorHeight <= MiddleRowBottom + 163 - 4, "status row inside the panel");

// Morph colours (bypass the STEEL->theme ink map: each theme defines its own).
struct Colours { uint32_t accent, dim, text, live; };
constexpr uint32_t pack(int r, int g, int b) { return uint32_t(r) << 16 | uint32_t(g) << 8 | uint32_t(b); }
constexpr uint32_t blend(uint32_t a, uint32_t b, double t) {
  auto ch = [](uint32_t v, int s) { return int((v >> s) & 255); };
  return pack(int(ch(a, 16) + (ch(b, 16) - ch(a, 16)) * t + .5), int(ch(a, 8) + (ch(b, 8) - ch(a, 8)) * t + .5), int(ch(a, 0) + (ch(b, 0) - ch(a, 0)) * t + .5));
}
inline Colours colours(theme::Id id) {
  // Approved 2026-12-05: Orchid for GRAPHITE (the default); STEEL keeps lavender.
  const uint32_t accent = id == theme::Id::Steel ? pack(190, 150, 255) : pack(214, 140, 240);
  const uint32_t panel = theme::style(id).panelTop;
  return {accent, blend(accent, panel, .45), blend(accent, 0xFFFFFF, .25), blend(accent, 0xFFFFFF, .8)};
}
// Morph text on light buttons is unreadable in STEEL (2.3:1); there pressed
// buttons use the underline only.
inline bool textOnButtons(theme::Id id) { return id != theme::Id::Steel; }

// Short parameter names for the MORPH list.
inline void name(int id, char *out, size_t size) {
  for(int k = 0; k < DestinationCount; ++k) if(DestinationParams[k] == id && k != 11) { std::snprintf(out, size, "%s", Destinations[k]); return; }
  if(id == 23) { std::snprintf(out, size, "Volume"); return; }
  if(id == 4) { std::snprintf(out, size, "LFO 1 Rate"); return; }
  if(id == 11) { std::snprintf(out, size, "EG1 Sustain"); return; }
  if(id == 17) { std::snprintf(out, size, "EG2 Sustain"); return; }
  if(id == 27) { std::snprintf(out, size, "Hard Sync"); return; }
  if(id == 28) { std::snprintf(out, size, "VCF Slope"); return; }
  if(id == DistMode) { std::snprintf(out, size, "Dist Mode"); return; }
  if(id == DistDrive) { std::snprintf(out, size, "Dist Drive"); return; }
  if(id == DistMix) { std::snprintf(out, size, "Dist Mix"); return; }
  if(id == DistOutput) { std::snprintf(out, size, "Dist Output"); return; }
  if(id == DistPlace) { std::snprintf(out, size, "Dist Place"); return; }
  if(id == Width) { std::snprintf(out, size, "Width"); return; }
  if(id == VcfBKeytrack) { std::snprintf(out, size, "VCF B Keytrack"); return; }
  if(id == VcfBType) { std::snprintf(out, size, "VCF B Type"); return; }
  if(id == VcfBSlope) { std::snprintf(out, size, "VCF B Slope"); return; }
  if(id == VcfRoute) { std::snprintf(out, size, "VCF Route"); return; }
  if(id == Eg2Sync) { std::snprintf(out, size, "EG2 Loop"); return; }
  if(id == Eg2Rate) { std::snprintf(out, size, "EG2 Rate"); return; }
  if(id >= ExtraLfoFirst && id < NewMatrixFirst) {
    const char *f[] = {"Rate", "Pitch", "Filter", "Wave", "Clock", "Phase", "Polarity", "Digital", "Division"};
    std::snprintf(out, size, "LFO %d %s", (id - ExtraLfoFirst) / 9 + 2, f[(id - ExtraLfoFirst) % 9]); return;
  }
  if(matrixSlot(id) >= 0) { std::snprintf(out, size, "Matrix %d Amt", matrixSlot(id) + 1); return; }
  if(id >= OscSourceFirst && id < PositionRouteFirst) { const char *f[] = {"Source", "Table", "Slot", "Position", "Sample", "Frame"}; std::snprintf(out, size, "VCO%d %s", (id - OscSourceFirst) / 6 + 1, f[(id - OscSourceFirst) % 6]); return; }
  if(id >= RasterFirst && id < PreWidthCount) { std::snprintf(out, size, "VCO%d Raster", id - RasterFirst + 1); return; }
  if(id >= 34 && id < MatrixFirst) { std::snprintf(out, size, "%s", extraSpecs[id - 34].name); return; }
  std::snprintf(out, size, "Param %d", id);
}
} // namespace xs::morphUi
