// Xsynth 2000 ARP engine tests (standalone, no SDK). g++ -std=c++17 -O2 ArpTests.cpp
#include "Arp.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <random>
#include <vector>
#include <new>
static long allocs = 0; static bool trackAlloc = false;
void *operator new(std::size_t n) { if(trackAlloc) ++allocs; void *p = std::malloc(n ? n : 1); if(!p) throw std::bad_alloc(); return p; }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
using namespace xs::arp;
static int fails = 0, checks = 0;
#define CHECK(c, ...) do { ++checks; if(!(c)) { ++fails; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while(0)

#ifndef FUZZ_RUNS
#define FUZZ_RUNS 300
#endif
struct Ev { long long t; Out::Kind k; int pitch; float v; int f = 0; };
struct Host {
  Engine e; double sr = 48000, bpm = 120; bool playing = true; long long sample = 0; double ppqOffset = 0;
  std::mt19937 rng{1234}; int minBlock = 1, maxBlock = 1024;
  std::vector<Ev> ev; std::vector<Input> pendingIn;
  double ppq() const { return ppqOffset + sample * bpm / (60 * sr); }
  void run(long long samples, std::vector<std::pair<long long, Input>> keys = {}) {
    size_t ki = 0; long long end = sample + samples;
    static Out out[4096];
    while(sample < end) {
      int n = int(std::min<long long>(end - sample, std::uniform_int_distribution<int>(minBlock, maxBlock)(rng)));
      std::vector<Input> in;
      while(ki < keys.size() && keys[ki].first < sample + n) { Input k = keys[ki].second; k.offset = int(keys[ki].first - sample); in.push_back(k); ++ki; }
      Clock c{bpm, playing, ppq(), true, sr};
      int m = e.process(c, n, in.data(), int(in.size()), out, 4096);
      for(int i = 0; i < m; ++i) {
        CHECK(out[i].offset >= 0 && out[i].offset < n, "offset %d outside block %d", out[i].offset, n);
        if(i) CHECK(out[i].offset >= out[i - 1].offset, "unsorted");
        ev.push_back({sample + out[i].offset, out[i].kind, out[i].pitch, out[i].value, out[i].flags});
      }
      sample += n;
    }
  }
  std::vector<Ev> ons() const { std::vector<Ev> r; for(auto &x : ev) if(x.k == Out::NoteOn) r.push_back(x); return r; }
  bool balanced() const { int s[128] = {}; for(auto &x : ev) { if(x.k == Out::NoteOn) ++s[x.pitch]; if(x.k == Out::NoteOff) --s[x.pitch]; if(s[x.pitch] < 0) return false; } for(int i : s) if(i) return false; return true; }
  bool overlapFree() const { int s[128] = {}; for(auto &x : ev) { if(x.k == Out::NoteOn && ++s[x.pitch] > 1) return false; if(x.k == Out::NoteOff) --s[x.pitch]; } return true; }
};
static Input down(int p, float v = .8f) { return {0, uint8_t(p), true, v}; }
static Input up(int p) { return {0, uint8_t(p), false, 0}; }
static Pattern plain(int len = 16) { Pattern p; p.length = uint8_t(len); return p; }

static void timingExact(double sr, double bpm, double beats, int blockMax) {
  Host h; h.sr = sr; h.bpm = bpm; h.maxBlock = blockMax;
  h.e.settings.state = State::On; h.e.settings.restart = Restart::Song; h.e.settings.stepBeats = beats;
  h.e.pattern = plain();
  const long long total = (long long)(sr * 600);   // 10 minutes
  h.run(total, {{0, down(60)}});
  auto on = h.ons();
  const double stepSamples = beats * 60 / bpm * sr;
  long long expected = (long long)(total / stepSamples) + 1;
  CHECK((long long)on.size() >= expected - 1 && (long long)on.size() <= expected, "sr %g bpm %g: %zu ons, expected %lld", sr, bpm, on.size(), expected);
  int bad = 0;
  for(size_t k = 0; k < on.size(); ++k) { long long want = (long long)std::ceil(k * stepSamples - 1e-6); if(on[k].t != want && bad++ < 3) std::printf("  step %zu at %lld want %lld\n", k, on[k].t, want); }
  CHECK(bad == 0, "sr %g bpm %g beats %g: %d steps off the exact sample", sr, bpm, beats, bad);

}

static std::vector<int> pitches(Order o, std::vector<int> chord, int oct = 1, OctOrder oo = OctOrder::Up, int steps = 12) {
  Host h; h.e.settings.state = State::On; h.e.settings.order = o; h.e.settings.octaves = oct; h.e.settings.octOrder = oo;
  h.e.pattern = plain();
  std::vector<std::pair<long long, Input>> keys; for(int p : chord) keys.push_back({0, down(p)});
  h.run((long long)(steps * 6000 - 10), keys);
  std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch); return r;
}
// Chord mode: one held key, chord c from the table (by name), order o.
static std::vector<int> chordRun(const char *name, Order o, std::vector<int> keys, int steps = 8, chords::Voicing v = chords::Voicing::Close, int inv = 0,
                                 chords::Mode mode = chords::Mode::Fixed, int shape = 1, Scale sc = Scale::Off) {
  Host h; auto &S = h.e.settings; S.state = State::On; S.order = o; S.chordVoice = v; S.chordInv = inv; S.chordMode = mode; S.chordShape = shape; S.scale = sc;
  S.chord = -1; for(int i = 0; i < chords::Count; ++i) if(!std::strcmp(chords::Table[i].name, name)) S.chord = i;
  CHECK(S.chord >= 0, "chord %s exists", name);
  h.e.pattern = plain(); std::vector<std::pair<long long, Input>> k; for(int p : keys) k.push_back({0, down(p)});
  h.run((long long)(steps * 6000 - 10), k);
  std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch); return r;
}
static bool eq(const std::vector<int> &a, std::vector<int> b) { b.resize(std::min(a.size(), b.size())); return std::vector<int>(a.begin(), a.begin() + b.size()) == b && !b.empty(); }

int main() {
  // 1. sample-exact step times, random block sizes, 10 minutes
  timingExact(48000, 120, .25, 1024);
  timingExact(44100, 120, .25, 512);
  timingExact(96000, 133, 1. / 6, 4096);
  timingExact(44100, 87.3, .125, 64);
  // 2. orders
  CHECK(eq(pitches(Order::Up, {60, 64, 67}, 2), {60, 64, 67, 72, 76, 79, 60}), "UP 2 oct");
  CHECK(eq(pitches(Order::Down, {60, 64, 67}), {67, 64, 60, 67}), "DOWN");
  CHECK(eq(pitches(Order::UpDown, {60, 64, 67}), {60, 64, 67, 64, 60, 64}), "UP-DOWN");
  CHECK(eq(pitches(Order::UpDownIncl, {60, 64, 67}), {60, 64, 67, 67, 64, 60, 60}), "UP-DN INCL");
  CHECK(eq(pitches(Order::DownUp, {60, 64, 67}), {67, 64, 60, 64, 67}), "DOWN-UP");
  CHECK(eq(pitches(Order::Played, {67, 60, 64}), {67, 60, 64, 67}), "AS PLAYED");
  CHECK(eq(pitches(Order::Converge, {60, 62, 64, 65}), {60, 65, 62, 64}), "CONVERGE");
  CHECK(eq(pitches(Order::Diverge, {60, 62, 64, 65}), {64, 62, 65, 60}), "DIVERGE");
  CHECK(eq(pitches(Order::Thumb, {60, 64, 67}), {60, 64, 60, 67, 60, 64}), "THUMB");
  CHECK(eq(pitches(Order::Pinky, {60, 64, 67}), {67, 60, 67, 64, 67}), "PINKY");
  CHECK(eq(pitches(Order::Up, {60, 64}, 2, OctOrder::Alternate), {60, 72, 64, 76, 60}), "octave ALTERNATE");
  CHECK(eq(pitches(Order::Up, {60}, 3, OctOrder::UpDown), {60, 72, 84, 72, 60}), "octave UP-DOWN");
  CHECK(eq(pitches(Order::Up, {60}, 2, OctOrder::Down), {72, 60, 72}), "octave DOWN");
  { auto c = pitches(Order::Chord, {60, 64, 67}, 1, OctOrder::Up, 2); CHECK(c.size() == 6, "CHORD plays all held notes per step (%zu)", c.size()); }
  { auto a = pitches(Order::RandomOnce, {60, 62, 64, 65, 67}, 1, OctOrder::Up, 15), b = pitches(Order::RandomOnce, {60, 62, 64, 65, 67}, 1, OctOrder::Up, 15);
    CHECK(a == b && a.size() >= 10 && std::vector<int>(a.begin(), a.begin() + 5) == std::vector<int>(a.begin() + 5, a.begin() + 10), "RANDOM ONCE repeats"); }
  { auto w = pitches(Order::Walk, {60, 62, 64, 65, 67}, 1, OctOrder::Up, 64); bool ok = true;
    int idx[128]; int map[] = {60, 62, 64, 65, 67}; for(int i = 0; i < 5; ++i) idx[map[i]] = i;
    for(size_t i = 1; i < w.size(); ++i) if(std::abs(idx[w[i]] - idx[w[i - 1]]) != 1) ok = false;
    CHECK(ok && w.size() > 50, "WALK moves one note at a time"); }
  // SEQ: NOTE lane is a note index
  { Host h; h.e.settings.state = State::On; h.e.settings.order = Order::Seq; h.e.pattern = plain(4);
    int8_t idx[] = {0, 2, 1, 3}; for(int i = 0; i < 4; ++i) h.e.pattern.steps[i].note = idx[i];
    h.run(4 * 6000 - 10, {{0, down(60)}, {0, down(64)}, {0, down(67)}});
    std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch);
    CHECK(eq(r, {60, 67, 64, 72}), "SEQ index (3 wraps an octave up)"); }
  // 3. swing: odd steps late by L(2s-1)
  { Host h; h.e.settings.state = State::On; h.e.settings.swing = 2. / 3; h.e.pattern = plain(); h.maxBlock = 333;
    h.run(8 * 6000, {{0, down(60)}}); auto on = h.ons();
    CHECK(on.size() >= 8 && on[1].t == 8000 && on[2].t == 12000 && on[3].t == 20000, "swing 66.7%%: %lld %lld %lld", on[1].t, on[2].t, on[3].t); }
  // 4. tempo ramp: every step fires once, in order
  { Host h; h.e.settings.state = State::On; h.e.settings.restart = Restart::Song; h.e.pattern = plain();
    static Out out[4096]; double ppq = 0; long long s = 0; std::vector<long long> on;
    for(int b = 0; b < 4000; ++b) { double bpm = 90 + 80 * std::sin(b * .01); Input k = down(60); int n = 256;
      int m = h.e.process({bpm, true, ppq, true, 48000}, n, b == 0 ? &k : nullptr, b == 0, out, 4096);
      for(int i = 0; i < m; ++i) if(out[i].kind == Out::NoteOn) on.push_back(s + out[i].offset);
      ppq += n * bpm / (60 * 48000.); s += n; }
    long long expected = (long long)std::floor(ppq / .25 - 1e-9) + 1;
    bool mono = true; for(size_t i = 1; i < on.size(); ++i) if(on[i] <= on[i - 1]) mono = false;
    CHECK((long long)on.size() == expected && mono, "tempo ramp: %zu ons, expected %lld", on.size(), expected); }
  // 5. loop jump back to 0: clean release, restart on the grid
  { Host h; h.e.settings.state = State::On; h.e.settings.restart = Restart::Song; h.e.pattern = plain();
    for(auto &st : h.e.pattern.steps) st.gate = 200;   // long notes so something is sounding at the jump
    h.minBlock = h.maxBlock = 500; h.run(48000 * 2 + 123, {{0, down(60)}, {0, down(64)}});
    h.ppqOffset = -h.ppq();   // host loops back to bar 1
    size_t before = h.ev.size(); h.run(48000);
    bool offsFirst = true, seenOn = false; for(size_t i = before; i < h.ev.size() && h.ev[i].t == h.ev[before].t; ++i) { if(h.ev[i].k == Out::NoteOn) seenOn = true; if(h.ev[i].k == Out::NoteOff && seenOn) offsFirst = false; }
    CHECK(offsFirst && h.ev[before].k == Out::NoteOff, "jump: release first");
    CHECK(h.overlapFree(), "jump: no doubled notes"); }
  // 6. transport stop: everything released
  { Host h; h.e.settings.state = State::On; h.e.pattern = plain(); for(auto &st : h.e.pattern.steps) st.gate = 200;
    h.run(30000, {{0, down(60)}}); h.playing = false; h.run(100); h.e.settings.state = State::Off; h.run(100);
    CHECK(!h.ev.empty() && h.ev.back().k == Out::NoteOn && h.ev.back().pitch == 60, "turning off sounds the key still held");
    h.run(100, {{h.sample + 10, up(60)}});
    CHECK(h.balanced(), "stop/off: every note-on has its note-off"); }
  // 7. probability: deterministic and close to the setting
  { auto go = [](uint32_t seed) { Host h; h.e.settings.state = State::On; h.e.settings.seed = seed; h.e.pattern = plain();
      for(auto &st : h.e.pattern.steps) st.prob = 50;
      h.run(10000LL * 6000, {{0, down(60)}}); return h.ons(); };
    auto a = go(7), b = go(7), c = go(8);
    bool same = a.size() == b.size(); for(size_t i = 0; same && i < a.size(); ++i) same = a[i].t == b[i].t;
    CHECK(same, "same seed, same notes");
    CHECK(a.size() > 4800 && a.size() < 5200, "50%% probability gave %zu of 10000", a.size());
    CHECK(a.size() != c.size() || a[0].t != c[0].t || a[5].t != c[5].t, "different seed differs"); }
  // global CHANCE scales step probability
  { Host h; h.e.settings.state = State::On; h.e.settings.chance = .25; h.e.pattern = plain(); h.run(4000LL * 6000, {{0, down(60)}});
    CHECK(h.ons().size() > 900 && h.ons().size() < 1100, "chance 25%% gave %zu of 4000", h.ons().size()); }
  // 8. conditions
  auto condRun = [](Cond c, int a, int b, bool fill, int keysHeld, float vel, int loops) {
    Host h; h.e.settings.state = State::On; h.e.settings.fill = fill; h.e.pattern = plain(4);
    for(int i = 0; i < 4; ++i) h.e.pattern.steps[i].on = i == 0;
    h.e.pattern.steps[0].cond = c; h.e.pattern.steps[0].a = uint8_t(a); h.e.pattern.steps[0].b = uint8_t(b);
    std::vector<std::pair<long long, Input>> k; for(int i = 0; i < keysHeld; ++i) k.push_back({0, down(60 + i, vel)});
    h.run(loops * 4 * 6000LL - 10, k); std::vector<int> loopsPlayed; for(auto &x : h.ons()) loopsPlayed.push_back(int(x.t / 24000));
    loopsPlayed.erase(std::unique(loopsPlayed.begin(), loopsPlayed.end()), loopsPlayed.end()); return loopsPlayed; };
  CHECK(condRun(Cond::Ratio, 1, 2, false, 1, .8f, 6) == std::vector<int>({0, 2, 4}), "1:2");
  CHECK(condRun(Cond::Ratio, 3, 4, false, 1, .8f, 8) == std::vector<int>({2, 6}), "3:4");
  CHECK(condRun(Cond::First, 1, 1, false, 1, .8f, 4) == std::vector<int>({0}), "1ST");
  CHECK(condRun(Cond::NotFirst, 1, 1, false, 1, .8f, 4) == std::vector<int>({1, 2, 3}), "!1ST");
  CHECK(condRun(Cond::Fill, 1, 1, true, 1, .8f, 2).size() == 2 && condRun(Cond::Fill, 1, 1, false, 1, .8f, 2).empty(), "FILL");
  CHECK(condRun(Cond::Held, 3, 1, false, 3, .8f, 2).size() == 2 && condRun(Cond::Held, 3, 1, false, 2, .8f, 2).empty(), "HELD >= 3");
  CHECK(condRun(Cond::Hard, 1, 1, false, 1, 1.f, 2).size() == 2 && condRun(Cond::Hard, 1, 1, false, 1, .5f, 2).empty(), "HARD");
  { // PRE / !PRE follow the previous conditional step
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(2);
    h.e.pattern.steps[0].cond = Cond::Ratio; h.e.pattern.steps[0].a = 1; h.e.pattern.steps[0].b = 2;
    h.e.pattern.steps[1].cond = Cond::NotPre;
    h.run(8 * 6000 - 10, {{0, down(60)}}); std::vector<long long> t; for(auto &x : h.ons()) t.push_back(x.t / 6000);
    CHECK(t == std::vector<long long>({0, 3, 4, 7}), "!PRE plays when the 1:2 step did not"); }
  // 9. ratchets: 3 equal hits inside the step
  { Host h; h.e.settings.state = State::On; h.e.pattern = plain(1); h.e.pattern.steps[0].ratch = 3; h.maxBlock = 100;
    h.run(6000 - 10, {{0, down(60)}}); auto on = h.ons();
    CHECK(on.size() == 3 && on[0].t == 0 && on[1].t == 2000 && on[2].t == 4000, "ratchet x3 (%zu)", on.size());
    CHECK(h.overlapFree(), "ratchet notes do not overlap"); }
  // 10. polymeter: VEL lane of 5 under a 16-step trig lane
  { Host h; h.e.settings.state = State::On; h.e.pattern = plain(16); h.e.pattern.laneLen[Vel] = 5;
    for(int i = 0; i < 5; ++i) h.e.pattern.steps[i].vel = uint8_t(20 + 20 * i);
    h.run(20 * 6000 - 10, {{0, down(60)}}); auto on = h.ons(); bool ok = on.size() == 20;
    for(size_t i = 0; ok && i < on.size(); ++i) ok = std::lround(on[i].v * 127) == 20 + 20 * long(i % 5);
    CHECK(ok, "VEL lane length 5 repeats every 5 notes"); }
  { // pendulum direction
    Pattern p = plain(4); p.laneDir.fill(Dir::Pendulum); Host h; h.e.settings.state = State::On; h.e.pattern = p;
    for(int i = 0; i < 4; ++i) h.e.pattern.steps[i].note = int8_t(i);
    h.run(8 * 6000 - 10, {{0, down(60)}}); std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch - 60);
    CHECK(r == std::vector<int>({0, 1, 2, 3, 2, 1, 0, 1}), "PENDULUM"); }
  // 11. latch: release keeps playing, a fresh chord replaces
  { Host h; h.e.settings.state = State::Latch; h.e.pattern = plain();
    h.run(12 * 6000 - 10, {{0, down(60)}, {100, up(60)}, {6 * 6000 + 7, down(72)}, {6 * 6000 + 50, up(72)}});
    auto on = h.ons(); CHECK(on.size() >= 11 && on[3].pitch == 60 && on.back().pitch == 72, "latch"); }
  // 12. tie: note runs to the end of the next step, which does not retrigger
  { Host h; h.e.settings.state = State::On; h.e.pattern = plain(2); h.e.pattern.steps[0].tie = true;
    h.run(2 * 6000 - 1, {{0, down(60)}}); auto on = h.ons(); long long off = -1; for(auto &x : h.ev) if(x.k == Out::NoteOff) off = x.t;
    CHECK(on.size() == 1 && (off == -1 || off >= 11990), "tie (%zu ons, off %lld)", on.size(), off); }
  // 13. same pitch back to back with gate > 100%: off before on, never doubled
  { Host h; h.e.settings.state = State::On; h.e.pattern = plain(); for(auto &st : h.e.pattern.steps) st.gate = 180;
    h.run(16 * 6000, {{0, down(60)}}); CHECK(h.overlapFree(), "legato same pitch is never doubled"); }
  // 14. KEY restart: first step on the key's sample, no wait for the grid
  { Host h; h.e.settings.state = State::On; h.e.pattern = plain(); h.run(20000, {{12345, down(60)}});
    CHECK(!h.ons().empty() && h.ons()[0].t == 12345, "KEY restart fires at the key"); }
  // late-key catch on the BAR grid
  { Host h; h.e.settings.state = State::On; h.e.settings.restart = Restart::Bar; h.e.pattern = plain(); h.run(30000, {{24000 + 300, down(60)}});
    CHECK(!h.ons().empty() && h.ons()[0].t == 24300, "a key a little late still gets the downbeat"); }
  // 15. mod lanes are emitted on step changes
  { Host h; h.e.settings.state = State::On; h.e.pattern = plain(4); int8_t v[] = {0, 50, 50, -100};
    for(int i = 0; i < 4; ++i) h.e.pattern.steps[i].modA = v[i];
    h.run(4 * 6000 - 10, {{0, down(60)}}); std::vector<float> m; for(auto &x : h.ev) if(x.k == Out::ModA) m.push_back(x.v);
    CHECK(m.size() == 3 && m[1] == .5f && m[2] == -1.f, "MOD A events (%zu)", m.size()); }
  // 16. off = pass-through
  { Host h; h.run(1000, {{10, down(60)}, {500, up(60)}}); CHECK(h.ev.size() == 2 && h.ev[0].t == 10 && h.ev[1].t == 500, "pass-through"); }
  // ---- regression tests from the 2026-12-06 adversarial review
  { // order / octave change while keys are held takes effect
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(); h.run(3 * 6000 - 10, {{0, down(60)}, {0, down(64)}, {0, down(67)}});
    h.e.settings.order = Order::Down; h.e.settings.octaves = 2; size_t from = h.ons().size(); h.run(6 * 6000);
    auto on = h.ons(); CHECK(on.size() >= from + 6 && on[from].pitch == 64 && on[from + 1].pitch == 60 && on[from + 2].pitch == 79, "order change while held continues after the last note (got %d)", on.size() > from ? on[from].pitch : -1); }
  CHECK(eq(pitches(Order::Down, {60, 64, 67}, 2), {79, 76, 72, 67, 64, 60, 79}), "DOWN over 2 octaves comes down from the top");
  CHECK(eq(pitches(Order::UpDown, {60, 64, 67}, 2), {60, 64, 67, 72, 76, 79, 76, 72, 67, 64, 60}), "UP-DOWN spans the octave range");
  { // Off -> On with a key held: the arp starts, the pass-through note ends, nothing hangs
    Host h; h.run(1000, {{10, down(60)}}); h.e.settings.state = State::On; h.run(3 * 6000); h.run(1000, {{h.sample + 5, up(60)}}); h.run(6000);
    CHECK(h.ons().size() >= 3 && h.balanced(), "Off->On with a key held (%zu ons)", h.ons().size()); }
  { // Latch -> On with keys up stops
    Host h; h.e.settings.state = State::Latch; h.e.pattern = plain(); h.run(2 * 6000, {{0, down(60)}, {100, up(60)}});
    h.e.settings.state = State::On; size_t n0 = h.ons().size(); h.run(6 * 6000); CHECK(h.ons().size() <= n0 + 1 && h.balanced(), "LATCH->ON with keys up stops"); }
  { // Latch -> Off -> On, then a key plays
    Host h; h.e.settings.state = State::Latch; h.run(6000, {{0, down(60)}, {50, up(60)}}); h.e.settings.state = State::Off; h.run(100);
    h.e.settings.state = State::On; h.run(100); size_t n0 = h.ons().size(); h.run(2 * 6000, {{h.sample + 10, down(67)}});
    CHECK(h.ons().size() > n0 && h.ons().back().pitch == 67, "LATCH->OFF->ON then a key plays"); }
  { // rolled chord: notes that arrive within the collect window join the first step
    Host h; h.e.settings.state = State::On; h.e.settings.order = Order::Chord; h.maxBlock = 64;
    h.run(6000 - 10, {{0, down(67)}, {240, down(60)}, {480, down(64)}});
    int last3 = 0; for(auto &x : h.ons()) if(x.t == 480) ++last3;
    CHECK(last3 == 3 && h.overlapFree(), "rolled chord collected into step 1 (%d)", last3); }
  { // tie chain T T T _ holds one note to the end of step 3; tied step that fails its probability does not mute the next
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(4); for(int i = 0; i < 3; ++i) h.e.pattern.steps[i].tie = true;
    h.run(4 * 6000 - 10, {{0, down(60)}}); long long off = -1; for(auto &x : h.ev) if(x.k == Out::NoteOff) off = x.t;
    CHECK(h.ons().size() == 1, "tie chain: one note (%zu)", h.ons().size());
    h.run(20); for(auto &x : h.ev) if(x.k == Out::NoteOff) off = x.t; CHECK(off == 24000, "tie chain ends at step 4 (%lld)", off);
    Host k; k.e.settings.state = State::On; k.e.pattern = plain(2); k.e.pattern.steps[0].tie = true; k.e.pattern.steps[0].prob = 0;
    k.run(8 * 6000 - 10, {{0, down(60)}}); CHECK(k.ons().size() == 4, "failed tied step leaves the next step alone (%zu)", k.ons().size()); }
  { // keys released during a tie: the note still ends
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(2); h.e.pattern.steps[0].tie = true;
    h.run(3000, {{0, down(60)}, {1000, up(60)}}); h.run(20000); CHECK(h.balanced(), "tie released cleanly"); }
  { // SONG restart: a loop back plays the same notes as the first pass
    auto pass = [](Host &h) { long long t = h.sample; h.run(4 * 6000); std::vector<int> r; for(auto &x : h.ev) if(x.k == Out::NoteOn && x.t >= t) r.push_back(x.pitch); return r; };
    Host h; h.e.settings.state = State::On; h.e.settings.restart = Restart::Song; h.minBlock = h.maxBlock = 500;
    h.run(500, {{0, down(60)}, {0, down(64)}, {0, down(67)}}); h.ppqOffset = -h.ppq(); auto a = pass(h); h.ppqOffset = -h.sample * h.bpm / (60 * h.sr); auto b = pass(h);
    CHECK(a == b && a.size() == 4, "loop pass repeats exactly"); }
  { // host ppq jitter of +-3 samples and 960-tick rounding: no false seeks
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(); for(auto &st : h.e.pattern.steps) st.gate = 90;
    static Out out[4096]; std::mt19937 r(9); long long s = 0; int on = 0, off = 0;
    for(int b = 0; b < 4000; ++b) { double ppq = std::round((s * 120 / (60 * 48000.) + int(r() % 7 - 3) * 120 / (60 * 48000.)) * 960) / 960; Input k = down(60);
      int m = h.e.process({120, true, ppq, true, 48000}, 256, b ? nullptr : &k, b ? 0 : 1, out, 4096);
      for(int i = 0; i < m; ++i) { if(out[i].kind == Out::NoteOn) ++on; long long t = s + out[i].offset; if(out[i].kind == Out::NoteOff && std::llabs((t % 6000) - 5400) > 40) ++off; } s += 256; }
    CHECK(on == 171 && off < 3, "jitter + tick rounding: %d ons (171), %d cut notes", on, off); }
  { // tempo ramp 120 -> 240 with 2048-sample blocks: every step once, no cut notes
    Engine e; e.settings.state = State::On; e.settings.restart = Restart::Key; static Out out[4096]; double ppq = 0; long long s = 0; int on = 0; Input k = down(60);
    for(int b = 0; b < 188; ++b) { double bpm = 120 + 120 * b / 188.; int m = e.process({bpm, true, ppq, true, 48000}, 2048, b ? nullptr : &k, b ? 0 : 1, out, 4096);
      for(int i = 0; i < m; ++i) on += out[i].kind == Out::NoteOn; double b1 = 120 + 120 * (b + 1) / 188.; ppq += 2048 / 48000. * (bpm + b1) / 2 / 60; s += 2048; }
    long long expected = (long long)std::floor(ppq / .25) + 1; CHECK(std::llabs(on - expected) <= 1, "ramp with big blocks: %d ons, expected %lld", on, expected); }
  { // flush (0-sample) block and a block without process context keep the grid
    Engine e; e.settings.state = State::On; static Out out[4096]; double pps = 120 / (60 * 48000.); long long s = 0; std::vector<long long> on; Input k = down(60);
    for(int b = 0; b < 120; ++b) { Clock c{120, true, s * pps, true, 48000}; if(b == 40) { e.process(c, 0, nullptr, 0, out, 4096); c.valid = false; }
      int m = e.process(c, 256, b ? nullptr : &k, b ? 0 : 1, out, 4096); for(int i = 0; i < m; ++i) if(out[i].kind == Out::NoteOn) on.push_back(s + out[i].offset); s += 256; }
    bool grid = !on.empty(); for(auto t : on) grid &= t % 6000 == 0; CHECK(grid && on.size() == 6, "flush block keeps the grid (%zu)", on.size()); }
  { // BAR restart in 3/4: the pattern starts on the bar line
    Engine e; e.settings.state = State::On; e.settings.restart = Restart::Bar; static Out out[4096]; double pps = 120 / (60 * 48000.); long long s = 0, first = -1; Input k = down(60);
    for(int b = 0; b < 200; ++b) { Clock c{120, true, s * pps, true, 48000}; c.sigNum = 3; c.sigDen = 4; c.barPpq = std::floor(s * pps / 3) * 3; c.barValid = true;
      Input kk = k; kk.offset = 100; int m = e.process(c, 256, b == 100 ? &kk : nullptr, b == 100, out, 4096);
      for(int i = 0; i < m; ++i) if(out[i].kind == Out::NoteOn && first < 0) first = s + out[i].offset; s += 256; }
    // key at sample 25700 = ppq 1.07 (bar 1 starts at 0): next step on the 1/16 grid of that bar
    CHECK(first == 30000, "BAR 3/4 first step on the bar grid (%lld)", first); }
  { // PLAYED velocity follows each note's own key
    Host h; h.e.settings.state = State::On; h.e.settings.velocity = VelSource::Played; h.run(2 * 6000 - 10, {{0, down(60, .2f)}, {0, down(64, 1.f)}});
    auto on = h.ons(); CHECK(on.size() == 2 && std::fabs(on[0].v - .2f) < 1e-3 && std::fabs(on[1].v - 1.f) < 1e-3, "per-note played velocity"); }
  { // sustain pedal acts as a temporary latch
    Host h; h.e.settings.state = State::On; Input ped{0, 0, true, 0, -1, Input::Sustain}, pedUp{0, 0, false, 0, -1, Input::Sustain};
    h.run(4 * 6000, {{0, ped}, {0, down(60)}, {100, up(60)}}); size_t n1 = h.ons().size(); h.run(2 * 6000, {{h.sample + 1, pedUp}}); h.run(4 * 6000);
    CHECK(n1 == 4 && h.ons().size() <= 6 && h.balanced(), "sustain holds the arp, release stops it (%zu, %zu)", n1, h.ons().size()); }
  { // panic releases everything and forgets the keys
    Host h; h.e.settings.state = State::Latch; for(auto &st : h.e.pattern.steps) st.gate = 200; h.run(7000, {{0, down(60)}, {10, up(60)}});
    h.e.panic(); h.run(10); size_t n1 = h.ons().size(); h.run(30000); CHECK(h.balanced() && h.ons().size() == n1, "panic"); }
  { // output buffer smaller than a burst: notes are refused, never stranded
    Engine e; e.settings.state = State::On; e.settings.order = Order::Chord; for(auto &st : e.pattern.steps) { st.gate = 200; st.ratch = 4; }
    static Out out[16]; int snd[128] = {}; double ppq = 0; Input k[16]; for(int i = 0; i < 16; ++i) k[i] = down(40 + i);
    for(int b = 0; b < 400; ++b) { Input u[16]; for(int i = 0; i < 16; ++i) u[i] = up(40 + i);
      int m = e.process({120, true, ppq, true, 48000}, 64, b == 0 ? k : b == 300 ? u : nullptr, b == 0 || b == 300 ? 16 : 0, out, 16);
      for(int i = 0; i < m; ++i) { if(out[i].kind == Out::NoteOn) ++snd[out[i].pitch]; if(out[i].kind == Out::NoteOff) --snd[out[i].pitch]; } ppq += 64 * 120 / (60 * 48000.); }
    int bal = 0; for(int x : snd) bal += std::abs(x); CHECK(bal == 0 && e.dropped() > 0, "small buffer: %d stuck, %d refused", bal, e.dropped()); }
  { // SEQ negative index counts down from the top; pitches fold into the synth's range
    Host h; h.e.settings.state = State::On; h.e.settings.order = Order::Seq; h.e.pattern = plain(2); h.e.pattern.steps[0].note = -1; h.e.pattern.steps[1].note = 30;
    h.run(2 * 6000 - 10, {{0, down(60)}, {0, down(64)}, {0, down(67)}}); auto on = h.ons();
    CHECK(on.size() == 2 && on[0].pitch == 55 && on[1].pitch >= MinPitch && on[1].pitch <= MaxPitch, "SEQ -1 and fold (%d %d)", on.size() > 0 ? on[0].pitch : -1, on.size() > 1 ? on[1].pitch : -1); }
  { // a 17th key takes a free place when one of the 16 is released
    Host h; h.e.settings.state = State::On; h.e.settings.order = Order::Chord; std::vector<std::pair<long long, Input>> k;
    for(int i = 0; i < 17; ++i) k.push_back({0, down(40 + i)}); k.push_back({3000, up(40)});
    h.run(2 * 6000 - 10, k); int has56 = 0; for(auto &x : h.ons()) has56 += x.pitch == 56; CHECK(has56 == 1, "17th key joins"); }
  for(auto order:{Order::Chord,Order::Played}) { // no heap allocation while processing, including AS PLAYED sorting
    Engine e; e.settings.state = State::On; e.settings.order = order; static Out out[4096]; double ppq = 0; Input k[4] = {down(60), down(64), down(67), down(71)};
    allocs=0;trackAlloc = true; for(int b = 0; b < 5000; ++b) { e.process({120, true, ppq, true, 48000}, 256, b ? nullptr : k, b ? 0 : 4, out, 4096); ppq += 256 * 120 / (60 * 48000.); }
    trackAlloc = false; CHECK(allocs == 0, "%ld allocations in process() for order %d", allocs,int(order)); }
  { // The plugin's stable sort keeps same-sample host input ordering without heap allocations.
    std::array<Input,512> input{};for(size_t i=0;i<input.size();++i){input[i].offset=int((511-i)%64);input[i].noteId=int32_t(i);}
    allocs=0;trackAlloc=true;
    stableSort(input.begin(),input.end(),[](const Input&a,const Input&b){return a.offset<b.offset;});
    trackAlloc=false;CHECK(allocs==0,"%ld input sort allocations",allocs);
    for(size_t i=1;i<input.size();++i)CHECK(input[i-1].offset<input[i].offset || (input[i-1].offset==input[i].offset && input[i-1].noteId<input[i].noteId),"unstable input sort");
  }

  { // Bounded host identity ledger never sounds an untrackable key; panic releases all accepted keys.
    Engine e;std::array<Input,MaxPhysicalKeys+1> in{};
    for(int i=0;i<int(in.size());++i)in[i]={0,60,true,1.f,i};
    std::array<Out,MinOutCapacity> out{};
    const int n=e.process({120,true,0,true,48000},1,in.data(),in.size(),out.data(),out.size());
    int on=0;for(int i=0;i<n;++i)on+=out[i].kind==Out::NoteOn;
    CHECK(on==MaxPhysicalKeys&&e.dropped()==1,"host identity capacity must refuse untrackable notes");
    e.panic();const int m=e.process({120,true,1./24000,true,48000},1,nullptr,0,out.data(),out.size());
    int off=0;for(int i=0;i<m;++i)off+=out[i].kind==Out::NoteOff;
    CHECK(off==on,"panic did not release every accepted identity");
  }

  // ===== rev 3 additions: accent, slide, nudge, scale lock, ratchets 8, slots, play settings, rest advance
  { // accent: louder and flagged
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(2); h.e.pattern.steps[0].accent = true; h.e.pattern.steps[0].vel = 64; h.e.pattern.steps[1].vel = 64;
    h.run(2 * 6000 - 10, {{0, down(60)}}); auto on = h.ons();
    const float want = 64 / 127.f + .5f * (1 - 64 / 127.f);
    CHECK(on.size() == 2 && std::fabs(on[0].v - want) < 1e-4 && on[0].f == Out::Accent && on[1].f == 0 && std::fabs(on[1].v - 64 / 127.f) < 1e-4, "accent"); }
  { // slide: the slid note lasts past the next start, the next note glides
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(2); h.e.pattern.steps[0].slide = true; h.e.pattern.steps[1].note = 7;
    h.run(2 * 6000 - 10, {{0, down(60)}}); auto on = h.ons(); long long off60 = -1;
    for(auto &x : h.ev) if(x.k == Out::NoteOff && x.pitch == 60 && off60 < 0) off60 = x.t;
    CHECK(on.size() == 2 && on[1].pitch == 67 && on[1].t == 6000 && (on[1].f & Out::Glide) && off60 > 6000 && off60 <= 6003, "slide legato (off %lld)", off60);
    CHECK(h.balanced(), "slide balanced"); }
  { // slide into the same pitch: one long note, no retrigger
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(2); h.e.pattern.steps[0].slide = true;
    h.run(2 * 6000 - 10, {{0, down(60)}, {11000, up(60)}}); auto on = h.ons();
    CHECK(on.size() == 1 && h.balanced(), "slide same pitch keeps the note (%zu ons)", on.size()); }
  { // nudge: 1/48 step steps, both ways
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(4); h.e.pattern.steps[1].nudge = 12; h.e.pattern.steps[2].nudge = -12;
    h.run(4 * 6000 - 10, {{0, down(60)}}); auto on = h.ons();
    CHECK(on.size() == 4 && on[1].t == 7500 && on[2].t == 10500 && on[3].t == 18000, "nudge (%lld %lld)", on.size() > 2 ? on[1].t : -1, on.size() > 2 ? on[2].t : -1); }
  { // nudged steps keep sample-exact timing over a long run with random blocks
    Host h; h.e.settings.state = State::On; h.e.settings.restart = Restart::Song; h.e.pattern = plain(4); h.e.pattern.steps[1].nudge = 5; h.e.pattern.steps[3].nudge = -7;
    h.run(48000 * 60, {{0, down(60)}}); auto on = h.ons(); int bad = 0;
    for(size_t k = 0; k < on.size(); ++k) { int st = int(k % 4); double t = k * 6000. + (st == 1 ? 5 / 48. * 6000 : st == 3 ? -7 / 48. * 6000 : 0); if(on[k].t != (long long)std::ceil(t - 1e-6)) ++bad; }
    CHECK(bad == 0 && on.size() >= 479, "nudge timing over a minute (%d off, %zu ons)", bad, on.size()); }
  { // scale lock: snap (lower on a tie) and degrees
    auto run = [](Scale sc, bool deg, std::vector<int> notes) { Host h; h.e.settings.state = State::On; h.e.settings.scale = sc; h.e.settings.degrees = deg;
      h.e.pattern = plain(int(notes.size())); for(size_t i = 0; i < notes.size(); ++i) h.e.pattern.steps[i].note = int8_t(notes[i]);
      h.run((long long)notes.size() * 6000 - 10, {{0, down(60)}}); std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch); return r; };
    CHECK(run(Scale::Minor, false, {0, 4, 6, 11}) == std::vector<int>({60, 63, 65, 70}), "snap to C minor");
    CHECK(run(Scale::Minor, true, {0, 2, 7, -1, -3}) == std::vector<int>({60, 63, 72, 58, 55}), "C minor degrees");
    CHECK(run(Scale::PentaMinor, true, {1, 2, 5}) == std::vector<int>({63, 65, 72}), "penta minor degrees");
    CHECK(run(Scale::Off, true, {4}) == std::vector<int>({64}), "degrees without a scale = semitones"); }
  { // ratchets up to 8 with velocity ramp and pitch climb
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(1); auto &st = h.e.pattern.steps[0]; st.ratch = 8; st.ratchVel = -50; st.ratchPitch = 2; st.vel = 100;
    h.run(6000 - 10, {{0, down(60)}}); auto on = h.ons(); bool ok = on.size() == 8;
    for(size_t j = 0; ok && j < 8; ++j) ok = on[j].t == (long long)(j * 750) && on[j].pitch == 60 + 2 * int(j);
    CHECK(ok && std::fabs(on[7].v - 50 / 127.f) < 1e-4 && std::fabs(on[0].v - 100 / 127.f) < 1e-4, "ratchet 8 + ramp + climb"); }
  { // ratchet climb snaps to the scale; ratchet probability is deterministic
    Host h; h.e.settings.state = State::On; h.e.settings.scale = Scale::Major; h.e.pattern = plain(1); auto &st = h.e.pattern.steps[0]; st.ratch = 4; st.ratchPitch = 1;
    h.run(6000 - 10, {{0, down(60)}}); std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch);
    CHECK(r == std::vector<int>({60, 60, 62, 62}), "climb in C major (%d %d %d %d)", r.size() > 3 ? r[0] : 0, r.size() > 3 ? r[1] : 0, r.size() > 3 ? r[2] : 0, r.size() > 3 ? r[3] : 0);
    auto count = [](int prob) { Host h; h.e.settings.state = State::On; h.e.pattern = plain(1); h.e.pattern.steps[0].ratch = 8; h.e.pattern.steps[0].ratchProb = uint8_t(prob);
      h.run(16 * 6000 - 10, {{0, down(60)}}); return h.ons().size(); };
    const size_t a = count(50), b = count(50);
    CHECK(count(0) == 16 && count(100) == 128 && a == b && a > 16 + 30 && a < 128 - 30, "ratchet probability (%zu)", a); }
  { // slots: the switch waits for the end of the loop; the new pattern's play settings apply
    Host h; h.e.settings.state = State::On; h.e.pattern = plain(4);
    h.e.slots[1] = plain(4); for(auto &st : h.e.slots[1].steps) st.note = 12;
    h.e.slots[1].play.valid = true; h.e.slots[1].play.stepBeats = .5f; h.e.slots[1].play.gate = .5f;
    h.run(6000 + 100, {{0, down(60)}}); h.e.selectSlot(1); h.run(3 * 6000 - 100 + 2 * 12000 - 10); auto on = h.ons();
    CHECK(on.size() == 6 && on[3].pitch == 60 && on[4].pitch == 72 && on[4].t == 24000 && on[5].t == 36000 && h.e.slot() == 1 && h.e.settings.stepBeats == .5, "slot switch at loop end");
    Host k; k.e.settings.state = State::On; k.e.keepSettings = true; k.e.slots[1] = h.e.slots[1]; k.e.selectSlot(1); k.run(100);
    CHECK(k.e.slot() == 1 && k.e.settings.stepBeats == .25, "keep my settings"); }
  // Live slot rate/swing transitions must not fire the loop boundary twice.
  for(auto restart:{Restart::Key,Restart::Bar,Restart::Song})for(int block:{17,64,127,512}){
    Host h;h.minBlock=h.maxBlock=block;h.e.settings.state=State::On;h.e.settings.restart=restart;h.e.settings.collectMs=0;
    h.e.pattern=plain(4);h.e.slots[1]=plain(4);for(auto&st:h.e.slots[1].steps)st.note=12;
    auto&p=h.e.slots[1].play;p.valid=true;p.stepBeats=.5f;p.gate=.8f;p.swing=.625f;
    h.run(6100,{{0,down(60)}});h.e.selectSlot(1);h.run(72000-6100);
    std::vector<long long> on,off;
    for(const auto&e:h.ev){if(e.k==Out::NoteOn)on.push_back(e.t);if(e.k==Out::NoteOff)off.push_back(e.t);}
    CHECK((on==std::vector<long long>{0,6000,12000,18000,24000,39000,48000,63000}),"slot grid restarted/doubled boundary (mode %d, block %d)",int(restart),block);
    CHECK((off==std::vector<long long>{3000,9000,15000,21000,30000,42600,54000,66600}),"slot gate/swing not active on boundary (mode %d, block %d)",int(restart),block);
    CHECK(h.e.slot()==1&&h.e.settings.stepBeats==.5&&h.overlapFree(),"slot switch timing state");
    // A backward seek after a rate change can shift the phrase origin negative.
    h.e.settings.restAdvance=false;h.ppqOffset=-h.ppq();h.run(15000);
    CHECK(h.overlapFree(),"slot rate change then seek overlapped notes");
  }
  for(auto restart:{Restart::Key,Restart::Bar,Restart::Song})for(int block:{17,64,127}){
    Host h;h.minBlock=h.maxBlock=block;h.e.settings.state=State::On;h.e.settings.restart=restart;h.e.settings.collectMs=0;
    h.e.pattern=plain(3);h.e.slots[1]=plain(4);for(auto&st:h.e.slots[1].steps)st.note=12;
    auto&p=h.e.slots[1].play;p.valid=true;p.stepBeats=.5f;p.gate=1.f;p.swing=.5f;
    h.run(6100,{{0,down(60)}});h.e.selectSlot(1);h.run(42000-6100);
    std::vector<long long> b;for(auto&e:h.ons())if(e.pitch==72)b.push_back(e.t);
    const auto expected=restart==Restart::Key?std::vector<long long>{18000,30000}:std::vector<long long>{24000,36000};
    CHECK(b==expected,"noncoincident new grid (mode %d, block %d)",int(restart),block);
  }
  { // rest advance: rests consume a chord note
    auto run = [](bool adv) { Host h; h.e.settings.state = State::On; h.e.settings.restAdvance = adv; h.e.pattern = plain(4); h.e.pattern.steps[1].on = false;
      h.run(4 * 6000 - 10, {{0, down(60)}, {0, down(64)}, {0, down(67)}}); std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch); return r; };
    CHECK(run(false) == std::vector<int>({60, 64, 67}) && run(true) == std::vector<int>({60, 67, 60}), "rest advance"); }
  { // fuzz: random patterns with every feature, random keys, random blocks: no stuck notes, no double notes
    std::mt19937 r(77); int bad = 0;
    for(int it = 0; it < FUZZ_RUNS; ++it) {
      Host h; h.rng.seed(it); h.e.settings.state = it % 3 ? State::On : State::Latch; h.e.settings.order = Order(r() % int(Order::Count));
      h.e.settings.octaves = 1 + r() % 4; h.e.settings.scale = Scale(r() % int(Scale::Count)); h.e.settings.degrees = r() & 1; h.e.settings.stepBeats = (r() & 1) ? .125 : .25;
      h.e.settings.swing = .5 + (r() % 25) / 100.; h.e.settings.restAdvance = r() & 1; h.e.pattern = plain(1 + r() % 16);
      if(r() & 1) { auto &S = h.e.settings; S.chord = int(r() % (chords::Count + UserChords)); S.chordMode = chords::Mode(r() % 2); S.chordShape = int(r() % chords::ShapeCount);
        S.chordVoice = chords::Voicing(r() % int(chords::Voicing::Count)); S.chordInv = int(r() % 7); const int8_t iv[3] = {0, 4, 9}; h.e.setUserChord(int(r() % UserChords), iv, 3); }
      for(auto &st : h.e.pattern.steps) { st.on = r() % 4; st.tie = r() % 7 == 0; st.slide = r() % 4 == 0; st.accent = r() & 1; st.nudge = int8_t(int(r() % 47) - 23);
        st.ratch = uint8_t(1 + r() % 8); st.ratchVel = int8_t(int(r() % 201) - 100); st.ratchPitch = int8_t(int(r() % 25) - 12); st.ratchProb = uint8_t(r() % 101);
        st.gate = uint8_t(1 + r() % 200); st.prob = uint8_t(r() % 101); st.note = int8_t(int(r() % 49) - 24); }
      std::vector<std::pair<long long, Input>> k; long long t = 0;
      for(int n = 0; n < 12; ++n) { t += r() % 9000; int p = 36 + r() % 48; k.push_back({t, down(p)}); k.push_back({t + 1000 + r() % 20000, up(p)}); }
      std::sort(k.begin(), k.end(), [](auto &a, auto &b) { return a.first < b.first; });
      if(it % 5 == 0) h.e.selectSlot(1 + it % 3);
      h.run(t + 60000, k);   // the last key can go up at t + 21000; a 200 % gate on a swung step lasts up to 17760 samples
      if(h.e.settings.state == State::Latch) { h.e.settings.state = State::Off; h.run(2000); }
      if(!h.balanced() || !h.overlapFree()) ++bad;
    }
    CHECK(bad == 0, "fuzz: %d of %d runs left a note hanging or doubled", bad, FUZZ_RUNS); }
  // 17. CPU: 4 held notes, 1/32, ratchets, 256-sample blocks
  { Engine e; e.settings.state = State::On; e.settings.stepBeats = .125; e.pattern = plain(); for(int i = 0; i < 16; i += 3) e.pattern.steps[i].ratch = 4;
    static Out out[4096]; Input k[4] = {down(60), down(64), down(67), down(71)}; double ppq = 0; const int n = 256, blocks = 200000;
    auto t0 = std::chrono::steady_clock::now();
    for(int b = 0; b < blocks; ++b) { e.process({120, true, ppq, true, 48000}, n, b ? nullptr : k, b ? 0 : 4, out, 4096); ppq += n * 120 / (60 * 48000.); }
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), audio = double(n) * blocks / 48000;
    std::printf("CPU: %.4f %% of one core (%.2f s of audio in %.4f s)\n", 100 * s / audio, audio, s); }
  // ---- chord mode (one key -> chord, feeds the arp)
  CHECK(eq(chordRun("m9", Order::Up, {48}), {48, 51, 55, 58, 62, 48}), "chord m9 UP from one key");
  CHECK(eq(chordRun("maj7", Order::Down, {60}), {71, 67, 64, 60, 71}), "chord maj7 DOWN");
  { auto c = chordRun("m7", Order::Chord, {60}, 2); CHECK(c.size() == 8, "chord m7 as CHORD stabs: %zu notes in 2 steps", c.size()); }
  CHECK(eq(chordRun("maj", Order::Up, {60}, 6, chords::Voicing::Close, 1), {64, 67, 72, 64}), "chord inversion 1");
  CHECK(eq(chordRun("m9", Order::Up, {48}, 6, chords::Voicing::Open), {36, 51, 55, 58, 62, 36}), "chord BASS -8");
  CHECK(eq(chordRun("5", Order::Up, {48, 55}), {48, 55, 62, 48}), "two keys: chords merge, shared note once");
  // SCALE mode: C minor, 7TH shape on D gives m7b5
  CHECK(eq(chordRun("maj", Order::Up, {50}, 5, chords::Voicing::Close, 0, chords::Mode::Scale, 1, Scale::Minor), {50, 53, 56, 60, 50}), "SCALE 7TH on D in C minor = m7b5");
  // LEARN: hold 3 keys, learn, then one key plays that shape
  { Host h; auto &S = h.e.settings; S.state = State::On; h.e.pattern = plain();
    h.run(100, {{0, down(60)}, {0, down(63)}, {0, down(70)}});
    CHECK(h.e.learn(0), "learn with 3 keys held");
    CHECK(h.e.userChord(0).n == 3 && h.e.userChord(0).iv[1] == 3 && h.e.userChord(0).iv[2] == 10, "learned intervals 0 3 10");
    CHECK(!h.e.learn(8), "learn slot out of range refused");
    h.run(100, {{h.sample, up(60)}, {h.sample, up(63)}, {h.sample, up(70)}});
    h.ev.clear(); S.chord = chords::Count; h.run(5 * 6000 - 10, {{h.sample, down(50)}});
    std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch);
    CHECK(eq(r, {50, 53, 60, 50}), "user chord plays from one key"); }
  { Host h; auto &S = h.e.settings; S.state = State::On; h.e.pattern = plain(); S.chord = chords::Count + 3;   // empty user slot = the key itself
    h.run(3 * 6000 - 10, {{0, down(60)}}); std::vector<int> r; for(auto &x : h.ons()) r.push_back(x.pitch); CHECK(eq(r, {60, 60}), "empty user slot plays the key"); }
  // chord change while running rebuilds, and every note-on still gets its note-off
  { Host h; auto &S = h.e.settings; S.state = State::On; S.order = Order::Chord; h.e.pattern = plain(); S.chord = 0;
    h.run(48000, {{0, down(60)}}); S.chord = 60; h.run(48000); S.chord = -1; h.run(48000, {{h.sample + 10, up(60)}}); h.run(48000);
    CHECK(h.balanced() && h.overlapFree(), "chord changes while running: balanced, no doubled notes"); }
  // every chord, voicing and inversion through the engine with many keys stays balanced and in range
  { Host h; auto &S = h.e.settings; S.state = State::On; S.order = Order::Chord; h.e.pattern = plain(); bool range = true;
    std::vector<std::pair<long long, Input>> k; for(int p : {0, 12, 60, 64, 67, 71, 74, 120, 127}) k.push_back({0, down(p)});
    h.run(100, k);
    for(int c = 0; c < chords::Count; c += 3) for(int v = 0; v < int(chords::Voicing::Count); ++v) { S.chord = c; S.chordVoice = chords::Voicing(v); S.chordInv = c % 4; h.run(6000); }
    for(auto &x : h.ev) range &= x.pitch >= 0 && x.pitch <= 127;
    std::vector<std::pair<long long, Input>> u; for(auto &x : k) u.push_back({h.sample, up(x.second.pitch)});
    h.run(6000, u); S.state = State::Off; h.run(6000);
    CHECK(range && h.balanced(), "chord sweep with 9 keys: in range and balanced"); }

  std::printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
