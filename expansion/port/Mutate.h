// GPL-2.0-or-later. Intelligent preset mutation, phase 1 (design: mutation/MUTATION-DESIGN.md).
// Portable (no Windows). Per-parameter musical laws, section locks, seeded and reproducible.
// Only parameters the MORPH model already treats as sound (morph::kind != Excluded) ever move:
// structure, performance, routing and morph settings are never touched.
#pragma once
#include "Core.h"
#include "Morph.h"
#include "ParamNames.h"
#include <cmath>
#include <cstring>
namespace xs::mutate {

enum Section : int { Vco1, Vco2, Xmod, Mixer, Vcf, Dist, Amp, Lfo, Eg1, Eg2, Voice, Matrix, MorphSection, Wavetable, Other, SectionCount };
inline constexpr const char *SectionNames[] = {"VCO1", "VCO2", "XMOD", "MIXER", "VCF", "DIST", "AMP", "LFO", "EG1", "EG2", "VOICE", "MATRIX", "MORPH", "WAVETABLE", "OTHER"};
static_assert(sizeof SectionNames / sizeof *SectionNames == SectionCount);

inline bool starts(const char *s, const char *p) { return std::strncmp(s, p, std::strlen(p)) == 0; }
inline Section section(int id) {
  if((id >= MorphFirst && id < MorphEnd)||morphSourceExtension(id)) return MorphSection;
  if(id >= OscSourceFirst && id < PositionRouteFirst) return Wavetable; // source, table, slot, position, sample, frame
  char n[64]{}; morph::paramName(id, n, sizeof n);
  if(starts(n, "VCO1")) return Vco1; if(starts(n, "VCO2")) return Vco2;
  if(starts(n, "XMOD") || starts(n, "Hard Sync")) return Xmod;
  if(starts(n, "Mixer")) return Mixer; if(starts(n, "VCF")) return Vcf; if(starts(n, "Dist")) return Dist;
  if(starts(n, "Volume") || starts(n, "Width")) return Amp;
  if(starts(n, "LFO")) return Lfo; if(starts(n, "EG1")) return Eg1; if(starts(n, "EG2")) return Eg2;
  if(starts(n, "Glide") || starts(n, "Unison") || starts(n, "Master")) return Voice;
  if(starts(n, "Matrix")) return Matrix;
  return Other;
}

struct Options {
  double strength = .35;        // 0..1
  uint64_t seed = 1;
  bool keepVoicing = true;      // glide time and mode
  bool keepControls = true;     // matrix amounts (what the wheel, pressure, velocity... do)
  uint32_t locks = 0;           // bit per Section
};

// Always kept (phaos: pitch and volume): oscillator pitch, master tune, volume, distortion output trim.
inline bool alwaysKept(int id) { return id == 0 || id == 2 || id == MasterTune || id == 23 || id == DistOutput; }
inline bool movable(int id, const Options &o) {
  if(id < 0 || id >= Count || alwaysKept(id) || morph::kind(id) == morph::Kind::Excluded) return false;
  const Section s = section(id);
  if(s == Other || (o.locks >> s) & 1u) return false;
  if(o.keepVoicing && s == Voice && id != Detune) return false;
  if(o.keepControls && s == Matrix) return false;
  return true;
}

// Law: how far one mutation at strength 1 may move a continuous parameter (normalized sigma),
// and how likely a discrete parameter is to change. Pitch-type depths move little.
struct Law { double sigma, change, low = 0, high = 1; };
inline Law law(int id) {
  char n[64]{}; morph::paramName(id, n, sizeof n);
  const bool pitchy = std::strstr(n, "Pitch") != nullptr;
  if(pitchy) return {.04, .15};
  if(id == 22 || id == VcfBResonance) return {.20, .3, 0, .98};   // resonance capped (as the A>B PARAM bake)
  if(id == 21 || id == VcfBCutoff) return {.25, .3};
  if(std::strstr(n, "Rate") || std::strstr(n, "Attack") || std::strstr(n, "Decay") || std::strstr(n, "Release")) return {.22, .3};
  if(id == Detune) return {.15, .3};
  return {.25, .35};
}

class Rng {
public:
  explicit Rng(uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ull) { for(int i = 0; i < 4; ++i) next(); }
  uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
  double uniform() { return double(next() >> 11) * (1. / 9007199254740992.); }
  double gauss() { double u = std::max(uniform(), 1e-12), v = uniform(); return std::sqrt(-2 * std::log(u)) * std::cos(6.283185307179586 * v); }
private:
  uint64_t s;
};

inline double moveContinuous(double v, const Law &l, double strength, Rng &r) {
  double x = v + l.sigma * strength * r.gauss();
  for(int i = 0; i < 4 && (x < l.low || x > l.high); ++i) x = x < l.low ? 2 * l.low - x : 2 * l.high - x; // reflect
  return std::clamp(x, l.low, l.high);
}
inline double moveDiscrete(int id, double v, const Law &l, double strength, Rng &r) {
  const int steps = stepsFor(id); if(steps <= 0 || r.uniform() >= l.change * strength) return v;
  int k = int(std::lround(v * steps));
  if(r.uniform() < .7) k += r.uniform() < .5 ? -1 : 1; else k = int(r.uniform() * (steps + 1)); // mostly neighbours
  return double(std::clamp(k, 0, steps)) / steps;
}

// MUTATE: moves every movable parameter by the strength. strength 0 returns the source unchanged.
inline State mutate(const State &source, const Options &o) {
  State out = source; if(!(o.strength > 0)) return out;
  const double s = std::min(1., o.strength);
  for(int id = 0; id < Count; ++id) {
    if(!movable(id, o)) continue;
    Rng r(o.seed * 0x9E3779B97F4A7C15ull + uint64_t(id) * 0xD1B54A32D192ED03ull); // one stream per id: locks don't reshuffle the rest
    const Law l = law(id);
    out[id] = stepped(id, morph::kind(id) == morph::Kind::Discrete ? moveDiscrete(id, source[id], l, s, r) : moveContinuous(source[id], l, s, r));
  }
  return out;
}

// BREED: each section comes whole from one parent (sections stay coherent), then a light mutation.
// Never-movable parameters always come from `a` (the current patch).
inline State breed(const State &a, const State &b, const Options &o) {
  Rng r(o.seed ^ 0xB5EEDull); uint32_t fromB = 0;
  for(int s = 0; s < SectionCount; ++s) if(r.uniform() < .5) fromB |= 1u << s;
  State child = a;
  for(int id = 0; id < Count; ++id) if(movable(id, o) && ((fromB >> section(id)) & 1u)) child[id] = b[id];
  Options light = o; light.strength = o.strength * .5; light.seed = o.seed + 1;
  return mutate(child, light);
}
} // namespace xs::mutate
