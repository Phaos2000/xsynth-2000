// GPL-2.0-or-later. MUTATE sheet controller: turns the sheet's settings into a generate
// request, keeps the candidate generations (UNDO), and answers audition / keep / cancel.
// Template on the patch type and the engine's result type so it is tested without the engine;
// PresetEditorBridge instantiates it with xs::State and xs::mutate::Result (MutateGuard.h).
// The editor runs the request on its worker thread and hands the result back to accept().
#pragma once
#include "PresetMutateSheet.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
namespace xs::presets::mutatectl {
namespace ms = mutatesheet;

// What the engine is asked for. Mirrors xs::mutate::GenerateSpec + Options + Guard + RenderSpec,
// copied field by field by toSpec() so the sheet header never includes the engine.
struct Request {
  int mode = 0;                      // == xs::mutate::Mode (Mutate, Nearby, Breed, Random)
  double strength = .35; uint64_t seed = 1;
  bool keepVoicing = true, keepControls = true; uint32_t locks = 0;
  bool silent = true, clipping = true, dc = true, noise = true, harsh = true, tooClose = true, tooFar = false; int strict = 1;
  int note = 48; double hold = 1.5;
  int count = ms::CandidateCount, maxTries = 4 * ms::CandidateCount; double seconds = 3;
  bool morphB = false;               // KEEP writes the differences into MORPH snapshot B
};
inline Request request(const ms::State &s) {
  Request r; r.mode = int(s.mode); r.strength = s.strength / 100.; r.seed = s.seed;
  r.keepVoicing = s.keepVoicing; r.keepControls = s.keepControls; r.locks = s.locks;
  auto g = [&](int i) { return ((s.guards >> i) & 1u) != 0; };
  r.silent = g(0); r.clipping = g(1); r.dc = g(2); r.noise = g(3); r.harsh = g(4); r.tooClose = g(5); r.tooFar = g(6);
  r.strict = s.strict; r.note = ms::RenderMidi[s.render]; r.hold = ms::HoldSeconds[s.hold];
  r.morphB = s.target == ms::Target::MorphB; return r;
}
// Copies a Request into the engine's spec (any type with GenerateSpec's fields).
template <class Spec> void toSpec(const Request &r, Spec &g) {
  using ModeT = decltype(g.mode); using StrictT = decltype(g.guard.strict);
  g.mode = ModeT(r.mode); g.count = r.count; g.maxTries = r.maxTries; g.seconds = r.seconds;
  g.options.strength = r.strength; g.options.seed = r.seed; g.options.keepVoicing = r.keepVoicing; g.options.keepControls = r.keepControls; g.options.locks = r.locks;
  g.guard.strict = StrictT(r.strict); g.guard.silent = r.silent; g.guard.clipping = r.clipping; g.guard.dc = r.dc; g.guard.noise = r.noise;
  g.guard.harsh = r.harsh; g.guard.tooClose = r.tooClose; g.guard.tooFar = r.tooFar;
  g.render.note = r.note; g.render.hold = r.hold;
}
// RESULT readout: "8 kept of 17 tried: 3 harsh, 4 too close" (+ "stopped" / "time limit").
template <class Result> std::string summary(const Result &r, const char *const *names, int count) {
  std::string s = std::to_string(r.kept.size()) + " kept of " + std::to_string(r.tried) + " tried"; bool first = true;
  for (int i = 1; i < count; ++i) if (r.rejected[size_t(i)]) { s += first ? ": " : ", "; s += std::to_string(r.rejected[size_t(i)]) + " " + names[i]; first = false; }
  if (r.cancelled) s += " (stopped)"; else if (r.timedOut) s += " (time limit)";
  return s;
}

template <class Patch> class Session {
public:
  struct Generation { std::vector<Patch> patches; std::vector<ms::Tile> tiles; std::string summary; uint64_t seed = 1; };
  ms::State sheet;
  // Opens the sheet on the current patch. `from` is the preset name for the title bar.
  void begin(const Patch &origin, std::string from) {
    origin_ = origin; history_.clear(); auditioning_ = false;
    sheet.from = std::move(from); sheet.tiles.clear(); sheet.selected = -1; sheet.generations = 0; sheet.summary.clear(); sheet.busy = false;
  }
  const Patch &origin() const { return origin_; }
  bool auditioning() const { return auditioning_; }
  // GENERATE: marks the sheet busy and returns the request for the worker.
  Request start() { sheet.busy = true; sheet.seedFocused = false; return request(sheet); }
  // The worker's answer. Candidates are kept as a new generation; the next GENERATE continues
  // from the next unused seed, so pressing it again always gives new candidates.
  template <class Result> void accept(const Result &r, const char *const *rejectNames, int rejectCount) {
    sheet.busy = false;
    Generation g; g.seed = sheet.seed; g.summary = summary(r, rejectNames, rejectCount);
    for (auto &c : r.kept) {
      if (int(g.patches.size()) == ms::CandidateCount) break;
      g.patches.push_back(c.state); ms::Tile t; t.thumb = c.thumb; t.distance = c.distance; t.seed = c.seed; g.tiles.push_back(t);
    }
    if (g.patches.empty() && !history_.empty()) { sheet.summary = g.summary; } // nothing new: keep the previous tiles, show why
    else { history_.push_back(std::move(g)); show(); }
    sheet.setSeed(sheet.seed + uint64_t(std::max(1, r.tried)));
  }
  void failed(const std::string &why) { sheet.busy = false; sheet.summary = why; }
  // UNDO: back to the previous generation. Returns false when there is none.
  bool undo() { if (history_.size() < 2) return false; history_.pop_back(); show(); return true; }
  // Click on a tile: the patch to play live (the editor restores origin() on cancel).
  const Patch *audition(int i) { const Patch *p = candidate(i); auditioning_ = auditioning_ || p; return p; }
  const Patch *candidate(int i) const {
    if (history_.empty() || i < 0 || i >= int(history_.back().patches.size())) return nullptr;
    return &history_.back().patches[size_t(i)];
  }
  uint64_t candidateSeed(int i) const { return candidate(i) ? history_.back().tiles[size_t(i)].seed : 0; }
  int generations() const { return int(history_.size()); }
private:
  void show() {
    auto &g = history_.back(); sheet.tiles = g.tiles; sheet.summary = g.summary; sheet.selected = -1; sheet.generations = int(history_.size());
  }
  Patch origin_{}; std::vector<Generation> history_; bool auditioning_ = false;
};
} // namespace xs::presets::mutatectl
