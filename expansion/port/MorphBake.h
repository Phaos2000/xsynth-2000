// GPL-2.0-or-later. MORPH -> TABLE: bake a morph sweep into a wavetable
// (wavetable design §13.1, unified with MORPH). Renders the patch on the
// phase 3a private bake engine while the morph walks a path, one exact
// morph position per frame: frame 0 is A, the last frame is the far end.
// Off the UI and audio threads only.
#pragma once
#include "WaveBake.h" // brings Core.h, which Morph.h needs first
#include "Morph.h"
#include <memory>
#include <limits>
namespace xs::morph {

// Path in morph space: chain modes use x only (0 = A, 1 = last snapshot);
// VECTOR XY walks the square from (x0, y0) to (x1, y1), A corner to D corner by default.
struct BakePath { double x0 = 0, y0 = 0, x1 = 1, y1 = 1; };

// Frame f of F holds morph position f / (F - 1) for the whole of its slice of the
// timeline, so every frame is one exact morph state and A / the end are exact.
inline std::function<void(Engine &, double)> sweep(const Set &s, const State &patch, const table::BakeOptions &o, BakePath path = {}) {
  auto plan = std::make_shared<Plan>();
  plan->build(s, points(patch[MorphSnapshots]), patch.data(), vector(patch[MorphSnapshots]));
  std::array<double, MaxEntries> last; last.fill(std::nan(""));
  const int c = int(std::round(patch[MorphCurve] * 3)), policy = int(std::round(patch[MorphSwitch] * 2)), frames = table::bake::renderedFrameCount(o);
  const double start = o.start, span = std::max(1e-9, o.seconds - o.start), lead = std::min(.25 * span / frames, .03);
  return [=, previousTime = std::numeric_limits<double>::infinity()](Engine &e, double t) mutable {
    // FREEZE replays a new private engine for every frame. Its state must be
    // initialized even when the first morph values equal the preceding replay.
    if(t <= previousTime) last.fill(std::nan(""));
    previousTime = t;
    // Each state starts `lead` before its slice so engine smoothing has settled when the slice is analysed.
    const int f = std::clamp(int(std::floor((t + lead - start) / span * frames)), 0, frames - 1);
    const double u = frames > 1 ? double(f) / (frames - 1) : 0;
    const double x = path.x0 + (path.x1 - path.x0) * u, y = path.y0 + (path.y1 - path.y0) * u;
    const double p = curve(c, x), q = curve(c, y);
    const double dp = policy == AtNoteOn ? curve(c, path.x0) : p, dq = policy == AtNoteOn ? curve(c, path.y0) : q;
    for(int r = 0; r < plan->rows; ++r) {
      const double v = plan->value2(r, p, q, dp, dq, policy);
      if(v != last[r]) { e.set(plan->id[r], v); last[r] = v; }
    }
  };
}
inline table::Baked bakeMorph(const State &patch, const table::Document &users, const Set &s, table::BakeOptions o, BakePath path = {}, const table::ResynthControl &control = {}) {
  if(s.empty()) throw std::runtime_error("No morph to bake: store a B snapshot first");
  o.automate = sweep(s, patch, o, path);
  auto b = table::bakePatch(patch, users, o, control);
  b.bakeNote = "MORPH " + std::string(vector(patch[MorphSnapshots]) ? "A > D (XY)" : "SWEEP") + ", " + b.bakeNote;
  return b;
}
} // namespace xs::morph
