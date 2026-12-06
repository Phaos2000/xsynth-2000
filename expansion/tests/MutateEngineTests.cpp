// GPL-2.0-or-later. The MUTATE sheet against the real engine: sheet settings -> GenerateSpec
// (toSpec), generate() on the offline render, the result into the controller's tiles.
#include "MutateController.h"
#include "MutateGuard.h"
#include "NewInstanceDefaults.h"
#include <cctype>
#include <cmath>
#include <iostream>
using namespace xs; namespace mc = xs::presets::mutatectl; namespace ms = xs::presets::mutatesheet;
static int failures = 0;
static void check(bool ok, const char *what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } }
int main() {
  static_assert(int(mutate::Mode::Random) == int(ms::Mode::Random) && int(mutate::Strict::High) == 2, "sheet enums follow the engine");
  for (int i = 0; i < ms::LockCount; ++i) check(std::string(ms::LockNames[i]) == mutate::SectionNames[i], "LOCK chips = mutate::Section order");
  for (double d : {0., .1, .149, .15, .3, .399, .4, .9}) {
    mutate::Candidate c; c.distance = d; std::string w = c.label(); for (auto &ch : w) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    check(std::string(ms::distanceWord(d)) == w, "distance words = Candidate::label()");
  }
  auto init = newInstanceState(); init[24] = 1; init[21] = .6;
  mc::Session<State> s; s.begin(init, "INIT SAW");
  s.sheet.strength = 40; s.sheet.setSeed(7); s.sheet.locks = 1u << mutate::Vcf;
  auto rq = s.start(); rq.count = 3; rq.maxTries = 12; rq.seconds = 20;
  mutate::GenerateSpec g; mc::toSpec(rq, g);
  check(g.count == 3 && g.options.seed == 7 && g.options.strength == .4 && g.guard.strict == mutate::Strict::Mid && !g.guard.tooFar && g.render.note == 48, "spec from the sheet");
  table::Document users; auto r = mutate::generate(init, users, g);
  s.accept(r);
  check(!r.kept.empty() && int(s.sheet.tiles.size()) == int(r.kept.size()) && s.sheet.generations == 1, "real candidates become tiles");
  check(s.sheet.kept == int(r.kept.size()) && s.sheet.tried == r.tried && s.sheet.rejected[4] == r.rejected[mutate::Harsh] && s.sheet.rejected[0] == r.rejected[mutate::Silent], "RESULT readout and GUARD counts");
  static_assert(mutate::Silent == 1 && mutate::TooFar == 7, "GUARD chips 0..6 = Reject 1..7");
  bool envelopes = true; for (auto &t : s.sheet.tiles) for (float v : t.thumb) envelopes = envelopes && v >= 0 && v <= 1 && std::isfinite(v);
  check(envelopes, "thumbnails are 0..1 level envelopes");
  for (int i = 0; i < int(r.kept.size()); ++i) { auto *p = s.candidate(i); check(p && (*p)[21] == init[21], "VCF lock holds"); }
  check(s.sheet.seed == 7 + uint64_t(r.tried), "seed moves on");
  if (failures) { std::cerr << failures << " mutate engine check(s) failed\n"; return 1; }
  std::cout << "mutate engine tests passed (" << r.kept.size() << " of " << r.tried << ")\n"; return 0;
}
