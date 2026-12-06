// GPL-2.0-or-later. MUTATE controller: sheet -> request -> engine spec, generations, UNDO,
// audition, seeds. Uses stand-ins with the same shape as MutateGuard.h's types.
#include "MutateController.h"
#include <array>
#include <iostream>
using namespace xs::presets; namespace mc = xs::presets::mutatectl; namespace ms = xs::presets::mutatesheet;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
struct Patch { int value = 0; };
enum class FakeMode { Mutate, Nearby, Breed, Random }; enum class FakeStrict { Low, Mid, High };
struct FakeSpec { FakeMode mode{}; struct { double strength; uint64_t seed; bool keepVoicing, keepControls; uint32_t locks; } options{};
  struct { FakeStrict strict; bool silent, clipping, dc, noise, harsh, tooClose, tooFar; } guard{}; struct { int note; double hold; } render{}; int count = 0, maxTries = 0; double seconds = 0; };
struct FakeCandidate { Patch state; uint64_t seed = 0; double distance = 0; std::array<float, 64> thumb{}; };
struct FakeResult { std::vector<FakeCandidate> kept; int tried = 0; std::array<int, 9> rejected{}; bool cancelled = false, timedOut = false; };
static FakeResult result(int n, int tried, int base) { FakeResult r; r.tried = tried; for (int i = 0; i < n; ++i) { FakeCandidate c; c.state.value = base + i; c.seed = uint64_t(100 + i); c.distance = i * .1; r.kept.push_back(c); } return r; }
int main() {
  mc::Session<Patch> s; s.begin(Patch{7}, "DYSON SWARM");
  check(s.sheet.from == "DYSON SWARM" && s.origin().value == 7 && s.generations() == 0, "begin");
  s.sheet.mode = ms::Mode::Breed; s.sheet.strength = 20; s.sheet.setSeed(41377); s.sheet.keepControls = false; s.sheet.locks = 0x11;
  s.sheet.guards = 0x7F & ~(1u << 4); s.sheet.strict = 2; s.sheet.render = 0; s.sheet.hold = 2; s.sheet.target = ms::Target::MorphB;
  auto rq = s.start(); check(s.sheet.busy, "GENERATE marks busy");
  FakeSpec g; mc::toSpec(rq, g);
  check(g.mode == FakeMode::Breed && g.options.strength == .2 && g.options.seed == 41377 && g.options.keepVoicing && !g.options.keepControls && g.options.locks == 0x11, "options copied");
  check(g.guard.strict == FakeStrict::High && g.guard.silent && !g.guard.harsh && g.guard.tooFar && g.render.note == 24 && g.render.hold == 3 && g.count == 8 && g.maxTries == 32 && rq.morphB, "guard, render, count copied");
  auto r1 = result(8, 17, 10); r1.rejected[5] = 3; r1.rejected[6] = 4; r1.rejected[1] = 2;
  s.accept(r1);
  check(!s.sheet.busy && s.sheet.tiles.size() == 8 && s.sheet.generations == 1 && s.sheet.ran && s.sheet.kept == 8 && s.sheet.tried == 17, "first generation");
  check(s.sheet.rejected[0] == 2 && s.sheet.rejected[4] == 3 && s.sheet.rejected[5] == 4 && s.sheet.rejected[1] == 0, "rejections land on the GUARD chips (SILENT, HARSH, TOO CLOSE)");
  check(s.sheet.seed == 41377 + 17, "next GENERATE continues from the next unused seed");
  check(s.audition(3) && s.audition(3)->value == 13 && s.auditioning() && s.candidateSeed(3) == 103 && !s.audition(8), "audition a candidate");
  s.start(); s.accept(result(3, 32, 50));
  check(s.sheet.tiles.size() == 3 && s.sheet.generations == 2 && s.candidate(0)->value == 50, "second generation replaces the tiles");
  check(s.undo() && s.sheet.tiles.size() == 8 && s.candidate(0)->value == 10 && !s.undo(), "UNDO back to the first generation, then nothing");
  s.start(); FakeResult none; none.tried = 32; none.timedOut = true; none.rejected[5] = 32; s.accept(none);
  check(s.generations() == 1 && s.sheet.tiles.size() == 8 && s.sheet.kept == 0 && s.sheet.rejected[4] == 32 && s.sheet.note == "TIME LIMIT", "an empty run keeps the tiles and says why");
  s.start(); s.failed("RENDER FAILED"); check(!s.sheet.busy && s.sheet.note == "RENDER FAILED", "failure shown in RESULT");
  s.begin(Patch{1}, "X"); check(s.generations() == 0 && s.sheet.tiles.empty() && !s.candidate(0), "begin clears history");
  if (failures) { std::cerr << failures << " mutate controller check(s) failed\n"; return 1; }
  std::cout << "mutate controller tests passed\n"; return 0;
}
