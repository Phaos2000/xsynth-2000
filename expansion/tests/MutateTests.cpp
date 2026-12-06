// Mutation phase 1: laws, locks, kept parameters, reproducibility, breeding by whole sections.
#include "Mutate.h"
#include "NewInstanceDefaults.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
static int passes = 0, fails = 0;
#define CHECK(c, m) do { if(c) ++passes; else { ++fails; std::cerr << "FAIL " << __LINE__ << ": " << m << "\n"; } } while(0)
int main() {
  auto a = newInstanceState(); a[24] = 1; a[21] = .6; a[22] = .3;
  mutate::Options o; o.seed = 41377; o.strength = .35;
  auto m = mutate::mutate(a, o);
  int moved = 0; for(int id = 0; id < Count; ++id) if(m[id] != a[id]) ++moved;
  CHECK(moved > 10, "a 35 % mutation moves parameters: " << moved);
  for(int id = 0; id < Count; ++id) {
    if(!mutate::movable(id, o)) CHECK(m[id] == a[id], "unmovable id " << id << " changed");
    CHECK(valid(m[id]) && m[id] >= 0 && m[id] <= 1 && m[id] == stepped(id, m[id]), "id " << id << " out of range or unstepped");
  }
  for(int id : {0, 2, int(MasterTune), 23, int(DistOutput), int(Voices), int(Unison), int(MorphSource)}) CHECK(m[id] == a[id], "always kept " << id);
  CHECK(m[22] <= .98, "resonance cap");
  CHECK(mutate::mutate(a, o) == m, "same seed, same result");
  o.seed = 7; CHECK(mutate::mutate(a, o) != m, "another seed differs"); o.seed = 41377;
  { auto z = o; z.strength = 0; CHECK(mutate::mutate(a, z) == a, "strength 0 changes nothing"); }
  { auto l = o; l.locks = (1u << mutate::Vcf) | (1u << mutate::Eg1); auto ml = mutate::mutate(a, l); bool ok = true, rest = true;
    for(int id = 0; id < Count; ++id) { auto s = mutate::section(id); if((s == mutate::Vcf || s == mutate::Eg1) && ml[id] != a[id]) ok = false;
      if(s != mutate::Vcf && s != mutate::Eg1 && ml[id] != m[id]) rest = false; }
    CHECK(ok, "locked sections hold"); CHECK(rest, "locks don't reshuffle the unlocked sections"); }
  { double small = 0, big = 0; auto lo = o, hi = o; lo.strength = .1; hi.strength = .9;
    auto ml = mutate::mutate(a, lo), mh = mutate::mutate(a, hi);
    for(int id = 0; id < Count; ++id) { small += std::abs(ml[id] - a[id]); big += std::abs(mh[id] - a[id]); }
    CHECK(big > 3 * small, "strength scales the distance " << small << " vs " << big); }
  { auto b = a; for(int id = 0; id < Count; ++id) if(mutate::movable(id, o)) b[id] = stepped(id, 1 - a[id]);
    auto c = o; c.strength = 0; auto child = mutate::breed(a, b, c);
    for(int s = 0; s < mutate::SectionCount; ++s) { int fromA = 0, fromB = 0;
      for(int id = 0; id < Count; ++id) if(mutate::movable(id, c) && mutate::section(id) == s && a[id] != b[id]) (child[id] == a[id] ? fromA : fromB)++;
      CHECK(!(fromA && fromB), "section " << mutate::SectionNames[s] << " is whole"); } }
  int movable = 0, perSection[mutate::SectionCount]{}; for(int id = 0; id < Count; ++id) if(mutate::movable(id, o)) { ++movable; ++perSection[mutate::section(id)]; }
  std::cout << "movable " << movable << ":"; for(int s = 0; s < mutate::SectionCount; ++s) std::cout << " " << mutate::SectionNames[s] << "=" << perSection[s]; std::cout << "\n";
  for(int i = 0; i < 1000; ++i) { auto x = o; x.seed = i + 1; x.strength = 1; auto r = mutate::mutate(a, x); for(double v : r) if(!valid(v)) { CHECK(false, "NaN"); break; } }
  std::cout << passes << " passed, " << fails << " failed\n"; return fails ? 1 : 0;
}
