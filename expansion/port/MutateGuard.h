// GPL-2.0-or-later. Intelligent preset mutation, phase 2: the quality guard (design: mutation/MUTATION-DESIGN.md §3-§4).
// Every candidate renders one note on a private offline Engine (table::renderPatch, the bake path);
// the live engine is never touched. Features are measured on the render, rules reject duds,
// and a sound distance labels survivors near / mid / far. Worker thread only.
#pragma once
#include "Mutate.h"
#include "WaveBake.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <complex>
#include <string>
#include <vector>
namespace xs::mutate {

enum class Mode : int { Mutate, Nearby, Breed, Random };
enum class Strict : int { Low, Mid, High };
enum Reject : int { Accepted, Silent, Clipping, DcOffset, NoiseOnly, Harsh, TooClose, TooFar, RenderFailed, RejectCount };
inline constexpr const char *RejectNames[] = {"ok", "silent", "clipping", "DC", "noise only", "harsh", "too close", "too far", "render failed"};
static_assert(sizeof RejectNames / sizeof *RejectNames == RejectCount);

// Cheap features: one FFT every 2048 samples (Hann, 2048 points).
struct Features {
  double peakDb = -200, rmsDb = -200, dc = 0;   // dc: |mean| / rms
  double centroid = 0, flatness = 0, high = 0;  // high: share of energy above 6 kHz
  double attack = 0, sustain = 0, tail = 0;     // s to -3 dB of max; level at the end of the hold vs max (dB); level after release vs max (dB)
  double early = 0, late = 0;                   // centroid in the first and last third (for "Evolving")
  bool valid = false;
};

namespace detail {
inline void fft(std::vector<std::complex<double>> &a) {
  const size_t n = a.size();
  for(size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for(; j & bit; bit >>= 1) j ^= bit; j ^= bit; if(i < j) std::swap(a[i], a[j]); }
  for(size_t len = 2; len <= n; len <<= 1) {
    const double ang = -2 * 3.141592653589793 / double(len); const std::complex<double> w(std::cos(ang), std::sin(ang));
    for(size_t i = 0; i < n; i += len) { std::complex<double> u(1); for(size_t k = 0; k < len / 2; ++k) { auto x = a[i + k], y = a[i + k + len / 2] * u; a[i + k] = x + y; a[i + k + len / 2] = x - y; u *= w; } }
  }
}
inline double db(double x) { return 20 * std::log10(std::max(x, 1e-10)); }
} // namespace detail

// `hold` = seconds the key is held inside `x` (the rest is the release tail).
inline Features measure(const std::vector<float> &x, double rate, double hold) {
  Features f; if(x.size() < 4096) return f;
  double sum = 0, sq = 0, peak = 0; for(float v : x) { sum += v; sq += double(v) * v; peak = std::max(peak, double(std::abs(v))); }
  const double rms = std::sqrt(sq / x.size()); f.peakDb = detail::db(peak); f.rmsDb = detail::db(rms); f.dc = rms > 0 ? std::abs(sum / x.size()) / rms : 0;
  constexpr size_t N = 2048; std::vector<std::complex<double>> b(N); std::vector<double> frameDb, frameCentroid;
  double eAll = 0, eHigh = 0, flatSum = 0, cSum = 0, wSum = 0;
  for(size_t at = 0; at + N <= x.size(); at += N) {
    double frameSq = 0;
    for(size_t i = 0; i < N; ++i) { const double w = .5 - .5 * std::cos(2 * 3.141592653589793 * i / (N - 1)); b[i] = x[at + i] * w; frameSq += double(x[at + i]) * x[at + i]; }
    detail::fft(b); double e = 0, ec = 0, eh = 0, logSum = 0; int bins = 0;
    for(size_t k = 1; k < N / 2; ++k) { const double p = std::norm(b[k]) + 1e-20, hz = k * rate / N; e += p; ec += p * hz; if(hz > 6000) eh += p; logSum += std::log(p); ++bins; }
    const double c = e > 0 ? ec / e : 0; frameDb.push_back(detail::db(std::sqrt(frameSq / N))); frameCentroid.push_back(c);
    if(e > 1e-12) { eAll += e; eHigh += eh; cSum += c * e; wSum += e; flatSum += e * std::exp(logSum / bins) / (e / bins); }
  }
  if(frameDb.empty() || !(wSum > 0)) return f;
  f.centroid = cSum / wSum; f.high = eHigh / eAll; f.flatness = flatSum / wSum;
  const double top = *std::max_element(frameDb.begin(), frameDb.end()); const double hop = double(N) / rate;
  size_t a = 0; while(a < frameDb.size() && frameDb[a] < top - 3) ++a; f.attack = a * hop;
  const size_t holdEnd = std::min(frameDb.size() - 1, size_t(hold / hop)); f.sustain = frameDb[holdEnd > 0 ? holdEnd - 1 : 0] - top; f.tail = frameDb.back() - top;
  const size_t third = std::max<size_t>(1, std::min(holdEnd, frameDb.size()) / 3);
  for(size_t i = 0; i < third; ++i) f.early += frameCentroid[i] / third;
  for(size_t i = 0; i < third; ++i) f.late += frameCentroid[std::min(frameDb.size() - 1, holdEnd - third + i)] / third;
  f.valid = true; return f;
}

// Weighted, normalized feature difference (§4): measured on the sound, never on the knobs.
// Roughly 0.05 = "nothing happened", 0.3 = clearly different, 1+ = another sound.
inline double distance(const Features &a, const Features &b) {
  if(!a.valid || !b.valid) return 10;
  auto oct = [](double x, double y) { return std::abs(std::log2((x + 50) / (y + 50))); };
  const double d[] = {oct(a.centroid, b.centroid) / 2, std::abs(a.rmsDb - b.rmsDb) / 24, std::abs(a.flatness - b.flatness) * 2,
    std::abs(a.high - b.high) * 2, std::abs(std::log2((a.attack + .01) / (b.attack + .01))) / 4, std::abs(a.sustain - b.sustain) / 30,
    std::abs(a.tail - b.tail) / 40, oct(a.late, b.late) / 3};
  double s = 0; for(double v : d) s += v * v; return std::sqrt(s);
}

struct Guard {
  Strict strict = Strict::Mid;
  bool silent = true, clipping = true, dc = true, noise = true, harsh = true, tooClose = true, tooFar = true; // chips
  double nearbyBand = .45; // NEARBY: reject above this distance
};
struct Limits { double silentDb, dcRatio, flatness, high, close; };
// §3 thresholds. DC is per RMS; LOW/MID allow the DC a narrow pulse wave really makes.
inline Limits limits(Strict s) {
  switch(s) { case Strict::Low: return {-60, .25, .75, .60, .02}; case Strict::High: return {-44, .02, .5, .35, .08}; default: return {-50, .10, .6, .45, .05}; }
}
inline Reject judge(const Features &f, const Features &source, const Guard &g, Mode mode) {
  const Limits l = limits(g.strict);
  if(!f.valid) return RenderFailed;
  if(g.silent && f.rmsDb < l.silentDb) return Silent;
  if(g.clipping && (f.peakDb > 0 || (source.valid && f.peakDb > source.peakDb + 6))) return Clipping;
  if(g.dc && f.dc > l.dcRatio) return DcOffset;
  if(g.noise && f.flatness > l.flatness) return NoiseOnly;
  if(g.harsh && f.high > l.high) return Harsh;
  const double d = distance(f, source);
  if(g.tooClose && mode != Mode::Random && d < l.close) return TooClose;
  if(g.tooFar && mode == Mode::Nearby && d > g.nearbyBand) return TooFar;
  return Accepted;
}

struct RenderSpec { int note = 48; float velocity = .8f; double hold = 1.5, tail = .5, rate = 48000; };
// Renders one held note (released after `hold`) on a private engine; empty on silence/failure.
inline std::vector<float> render(const State &patch, const table::Document &users, const RenderSpec &r, const std::atomic<bool> *cancel = nullptr) {
  table::ResynthControl control; control.cancel = cancel;
  const int note = r.note;
  auto hook = [&](Engine &e, double t) { if(t >= r.hold && t < r.hold + 16 / r.rate) e.note(note, false); };
  try { return table::renderPatch(patch, users, note, r.velocity, r.hold + r.tail, r.rate, table::CapturePoint::Output, control, nullptr, hook); }
  catch(const std::exception &) { return {}; }
}

// A candidate's parameters and immutable USER assets are one sound. Never
// audition or save the state with a different document's slot mappings.
struct Patch { State state{}; table::Document doc; };
struct Candidate : Patch {
  uint64_t seed = 0; double distance = 0; Features features;
  std::array<float, 64> thumb{};    // level envelope 0..1 for the tile
  Reject reason = Accepted;
  std::string morphBReason; // computed by the editor worker, not the audio guard
  const char *label() const { return distance < .15 ? "near" : distance < .4 ? "mid" : "far"; }
};
struct Result { std::vector<Candidate> kept; int tried = 0; std::array<int, RejectCount> rejected{}; bool cancelled = false, timedOut = false;
  std::string summary() const { std::string s = "rejected " + std::to_string(tried - int(kept.size())) + " of " + std::to_string(tried); bool first = true;
    for(int i = 1; i < RejectCount; ++i) if(rejected[i]) { s += first ? ": " : ", "; s += std::to_string(rejected[i]) + " " + RejectNames[i]; first = false; } return s; } };

inline std::array<float, 64> thumbnail(const std::vector<float> &x) {
  std::array<float, 64> t{}; if(x.empty()) return t; const size_t n = x.size() / 64 + 1; float top = 1e-9f;
  for(size_t i = 0; i < 64; ++i) { double s = 0; size_t c = 0; for(size_t k = i * n; k < std::min(x.size(), (i + 1) * n); ++k, ++c) s += double(x[k]) * x[k]; t[i] = float(std::sqrt(c ? s / c : 0)); top = std::max(top, t[i]); }
  for(auto &v : t) v /= top; return t;
}

struct GenerateSpec {
  Mode mode = Mode::Mutate; Options options; Guard guard; RenderSpec render; int count = 7, maxTries = 28; double seconds = 3;
  const State *partner = nullptr;   // BREED
  const std::atomic<bool> *cancel = nullptr;
};
// Over-generates up to maxTries (4x) and stops at `count` good candidates or after `seconds`.
// Reproducible: try k uses seed options.seed + k.
inline Result generate(const State &base, const table::Document &users, const GenerateSpec &g) {
  Result out; const auto start = std::chrono::steady_clock::now();
  const auto sourceAudio = render(base, users, g.render, g.cancel);
  if(g.cancel && g.cancel->load(std::memory_order_relaxed)) { out.cancelled = true; return out; }
  const Features source = measure(sourceAudio, g.render.rate, g.render.hold);
  for(int k = 0; k < g.maxTries && int(out.kept.size()) < g.count; ++k) {
    if(g.cancel && g.cancel->load(std::memory_order_relaxed)) { out.cancelled = true; break; }
    if(k > 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > g.seconds) { out.timedOut = true; break; }
    Options o = g.options; o.seed = g.options.seed + uint64_t(k);
    if(g.mode == Mode::Nearby) o.strength = std::min(o.strength, .5) * .5;
    if(g.mode == Mode::Random) { o.strength = 1; o.keepVoicing = false; }
    Candidate c; c.seed = o.seed; c.doc = users;
    // BREED preserves A's source/table/slot selectors (structural, not movable).
    // The inherited scalar settings must therefore use A's assets too.
    c.state = g.mode == Mode::Breed && g.partner ? breed(base, *g.partner, o) : mutate(base, o);
    const auto audio = render(c.state, c.doc, g.render, g.cancel);
    if(g.cancel && g.cancel->load(std::memory_order_relaxed)) { out.cancelled = true; break; }
    ++out.tried;
    c.features = measure(audio, g.render.rate, g.render.hold); c.distance = distance(c.features, source); c.thumb = thumbnail(audio);
    c.reason = judge(c.features, source, g.guard, g.mode);
    if(c.reason == Accepted) out.kept.push_back(c); else ++out.rejected[c.reason];
  }
  return out;
}
} // namespace xs::mutate
