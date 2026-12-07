// GPL-2.0-or-later. Deterministic MIDI performance used by the mutation quality guard.
#pragma once
#include "PerformanceRenderer.h"
#include "NewInstanceDefaults.h"
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace xs::mutate {
struct RenderSpec {
  int note = 48;
  float velocity = .8f;
  double hold = 1.5, tail = .5, rate = 48000, bpm = 120;
  int blockSize = 64;
};

// A fresh instance, 50 ms of preroll, then one key pressed at beat zero in 4/4.
// Capture exactly the hold and tail from the stereo downmix before PROTECT.
// Use one BPM and the same neutral controller values for source and candidates.
inline std::vector<float> render(const State &patch, const table::Document &document, const RenderSpec &r,
                                 const std::atomic<bool> *cancel = nullptr) {
  auto stopped = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
  if(stopped() || r.note < 21 || r.note > 96 || !valid(r.velocity) || r.blockSize < 1 ||
     !std::isfinite(r.rate) || r.rate < 1 || !std::isfinite(r.bpm) || r.bpm <= 0 ||
     !std::isfinite(r.hold) || !std::isfinite(r.tail) || r.hold <= 0 || r.tail < 0) return {};
  const double preFrames = std::round(.05 * r.rate);
  const double heldFrames = std::round(r.hold * r.rate), tailFrames = std::round(r.tail * r.rate);
  if(heldFrames < 1 || preFrames + heldFrames + tailFrames > std::numeric_limits<int>::max()) return {};
  const int noteOn = int(preFrames), noteOff = noteOn + int(heldFrames), end = noteOff + int(tailFrames);
  try {
    PerformanceDenormals denormals;
    auto player = std::make_unique<PerformanceRenderer>();
    const auto *bank = &table::factoryBank();
    player->engine.state = newInstanceState();
    player->engine.setAssets(bank);
    player->engine.reset(r.rate);
    player->morph.setSampleRate(r.rate);
    auto base = patch;
    base[30] = .5;
    base[31] = base[Pressure] = base[Sustain] = base[Sostenuto] = base[AllNotesOff] = base[AllSoundsOff] = 0;
    player->restoreSound(base, bank, &document, 0, false);
    player->morph.setTempo(r.bpm);
    std::vector<float> mono(size_t(end - noteOn),0.f);
    const PerformanceLane *lanes = nullptr;
    for(int block = 0; block < end;) {
      if(stopped()) return {};
      const int frames = std::min(r.blockSize, end - block);
      const double ppq = (block - noteOn) * r.bpm / (60. * r.rate);
      arp::Clock clock{r.bpm, true, ppq, true, r.rate};
      clock.barValid = true;
      clock.barPpq = std::floor(ppq / 4.) * 4.;
      player->engine.transport(r.bpm, true, ppq, true, true);
      auto gather = [&](int offset, int n, arp::HostInputs &inputs, int &count) {
        const int start = block + offset, stop = start + n;
        if(noteOn >= start && noteOn < stop) arp::appendHostNoteOn(inputs, count, noteOn - start, r.note, 0, r.velocity, 1);
        if(noteOff >= start && noteOff < stop) arp::appendHostNoteOff(inputs, count, noteOff - start, r.note, 0, 1);
      };
      auto sample = [&](int offset, float left, float right) {
        const int frame = block + offset - noteOn;
        if(frame >= 0) mono[size_t(frame)] = .5f * (left + right);
      };
      player->renderPerformance(frames, clock, lanes, 0, [](int){}, gather, [](int,int,double){}, sample);
      block += frames;
    }
    return mono;
  } catch(const std::exception &) { return {}; }
}
} // namespace xs::mutate
