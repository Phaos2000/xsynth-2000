// GPL-2.0-or-later. MORPH modulator: snapshot morph A > B (> C > D).
// Design: docs/MORPH-MODULATOR-DESIGN.md (approved 2026-12-05).
//
// A is the patch itself (the host-visible parameters). B, C and D are sparse
// overlays of (parameter, normalized value). The processor-side Runtime sits
// between host writes and the engine: morphed parameters keep their host value
// for automation/publishing while the engine receives the morphed value.
// With no overlay entries the Runtime does nothing, so output stays bit-exact.
// No allocation after construction; every array is fixed-size.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "ExpansionParameters.h"
namespace xs::morph {

inline constexpr int MaxOverlays = 3;           // B, C, D
inline constexpr int MaxPoints = MaxOverlays + 1; // A..D
inline constexpr int MaxEntries = 512;          // per overlay; >= Count
inline constexpr int TickSamples = 16;          // control period of the morph stage
inline constexpr uint16_t FormatVersion = 1;    // MRPH sub-chunk version
inline constexpr size_t MaxPayloadBytes = 8192; // reserved in the EDT budget
static_assert(Count <= MaxEntries, "overlay capacity must cover every parameter id");

// Stream-relative control cadence. Host process callbacks and worker spans
// can end anywhere in a control period; neither is a new morph tick.
struct TickClock {
  int phase=0;
  void reset(){phase=0;}
  bool due() const {return phase==0;}
  int untilTick() const {return TickSamples-phase;} // samples renderable after handling this sample's tick
  int arpSpan() const {return due()?1:untilTick()+1;} // ARP runs before the tick on its boundary sample
  void advance(int samples){phase=(phase+samples)%TickSamples;}
};

// Combined editor sources. The legacy host selectors keep the original /13 encoding.
enum Source : int { Off, Wheel, PressureSource, Bend, Expression, Lfo1, Lfo2, Lfo3, Lfo4,
                    Velocity, KeySource, NoteRandom, Eg1, Eg2, ArpModA, ArpModB, SourceCount };
static_assert(ArpModA==MorphHostSourceCount&&SourceCount==MorphUiSourceCount,"source encoding");
inline constexpr const char *SourceNames =
  "OFF|Mod Wheel|Pressure|Pitch Bend|Expression|LFO 1|LFO 2|LFO 3|LFO 4|Velocity|Key|Note Random|EG1|EG2|Arp Mod A|Arp Mod B";
enum Curve : int { Linear, Exp, Log, SCurve };
inline constexpr const char *CurveNames = "LINEAR|EXP|LOG|S-CURVE";
enum Switch : int { HoldA, AtHalf, AtNoteOn };
inline constexpr const char *SwitchNames = "HOLD A|AT 50%|AT NOTE-ON";
inline constexpr const char *SnapshotNames = "A > B|A > B > C|A > B > C > D|VECTOR XY";

enum class Kind : uint8_t { Excluded, Continuous, Discrete };
// Structure, performance and side-effecting parameters never morph. Every
// parameter whose set() writes other parameters is in this list, so the
// Runtime may write morphed values through the ordinary engine.set().
constexpr Kind kind(int id) {
  if(id < 0 || id >= Count) return Kind::Excluded;
  if(id >= MorphFirst && id < MorphEnd) return Kind::Excluded;
  if(arpSourceExtension(id)||morphSourceExtension(id)) return Kind::Excluded;
  if(arpParameter(id)) return id == ArpGate || id == ArpSwing || id == ArpChance || id == ArpAccent ? Kind::Continuous : Kind::Excluded;
  if(id == 29 || id == 30 || id == 31 || id == AllNotesOff || id == AllSoundsOff) return Kind::Excluded; // power, bend, wheel, panic
  if(id == Pressure || id == Sustain || id == Sostenuto) return Kind::Excluded;
  if(id == Voices || id == VoicesExtension || id == VoiceMode || id == Unison || id == BendRange) return Kind::Excluded;
  if(matrixSource(id) || matrixDestination(id) || expandedDestination(id)) return Kind::Excluded;
  if(id >= DetuneRouteFirst && id < PreFourLfoCount) return Kind::Excluded;
  if(sourceExtension(id)) return Kind::Excluded;
  // Audit appendix: laws, quality, ranges, B-follow, attack shapes and sustain routings change what
  // other knobs mean (or the engine path), so they never morph. Only the distortion output trim does.
  if(id >= PreAuditCount && id < PreMorphCount && id != DistOutput) return Kind::Excluded;
  if(id >= PositionRouteFirst && id < RasterFirst) return Kind::Excluded;
  if(id >= BFilterRouteFirst && id < PreDistortionCount) return Kind::Excluded;
  if(id >= OscSourceFirst && id < PositionRouteFirst && (id - OscSourceFirst) % 6 < 3) return Kind::Excluded; // source/table/slot
  return stepsFor(id) == 0 ? Kind::Continuous : Kind::Discrete;
}

struct Entry { uint16_t id = 0; double value = 0; };
struct Overlay {
  int count = 0;
  std::array<Entry, MaxEntries> entries{};
  int find(int id) const { for(int i = 0; i < count; ++i) if(entries[i].id == id) return i; return -1; }
  bool put(int id, double value) {
    if(kind(id) == Kind::Excluded || !valid(value)) return false;
    value = stepped(id, value);
    int i = find(id);
    if(i >= 0) { entries[i].value = value; return true; }
    if(count >= MaxEntries) return false;
    entries[count++] = {uint16_t(id), value}; return true;
  }
  bool erase(int id) { int i = find(id); if(i < 0) return false; entries[i] = entries[--count]; return true; }
};
struct Set {
  std::array<Overlay, MaxOverlays> overlays{}; // B, C, D
  bool empty() const { for(auto &o : overlays) if(o.count) return false; return true; }
};

// ---------------------------------------------------------------- MRPH payload
// u8 overlays (0..3), u8 flags (0), u16 reserved (0); per overlay:
// u16 entries, then entries {u16 id, f64 value} little endian. A is not stored.
inline void put16(std::vector<uint8_t> &b, uint16_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); }
inline std::vector<uint8_t> encode(const Set &s) {
  int used = 0; for(int i = 0; i < MaxOverlays; ++i) if(s.overlays[i].count) used = i + 1;
  std::vector<uint8_t> b; if(!used) return b;
  b.push_back(uint8_t(used)); b.push_back(0); put16(b, 0);
  for(int o = 0; o < used; ++o) {
    const auto &ov = s.overlays[o]; put16(b, uint16_t(ov.count));
    for(int i = 0; i < ov.count; ++i) {
      put16(b, ov.entries[i].id); uint64_t bits; std::memcpy(&bits, &ov.entries[i].value, 8);
      for(int j = 0; j < 8; ++j) b.push_back(uint8_t(bits >> (8 * j)));
    }
  }
  return b;
}
// Tolerant decoder: invalid entries are skipped one by one; a malformed frame
// (truncation, wrong counts) rejects the whole payload and yields an empty Set.
inline bool decode(const uint8_t *p, size_t n, uint16_t version, Set &out) {
  out = {};
  if(version != FormatVersion) return false; // unknown future format: play A
  if(n == 0) return true;
  if(n < 4 || n > MaxPayloadBytes || p[0] > MaxOverlays) return false;
  size_t at = 4; Set s;
  for(int o = 0; o < p[0]; ++o) {
    if(n - at < 2) return false;
    int count = p[at] | (p[at + 1] << 8); at += 2;
    if(count > MaxEntries || n - at < size_t(count) * 10) return false;
    for(int i = 0; i < count; ++i, at += 10) {
      int id = p[at] | (p[at + 1] << 8); uint64_t bits = 0;
      for(int j = 0; j < 8; ++j) bits |= uint64_t(p[at + 2 + j]) << (8 * j);
      double v; std::memcpy(&v, &bits, 8);
      s.overlays[o].put(id, v); // drops excluded/out-of-range/non-finite; duplicates keep the last
    }
  }
  if(at != n) return false;
  out = s; return true;
}

// ---------------------------------------------------------------- shaping
inline double curve(int c, double t) {
  switch(c) {
    case Exp: return (std::exp2(4 * t) - 1) / 15;  // exact 0 and 1
    case Log: return 1 - (1 - t) * (1 - t);
    case SCurve: return t * t * (3 - 2 * t);
    default: return t;
  }
}
inline int snapshotsStep(double n) { return int(std::round(std::clamp(n, 0., 1.) * 3)); }
inline int points(double snapshotsParam) { return std::min(MaxPoints, 2 + snapshotsStep(snapshotsParam)); }
// VECTOR XY: A, B, C, D sit on the corners of a square (A bottom-left, B bottom-right,
// C top-left, D top-right); X and Y blend bilinearly. Each corner inherits from A only.
inline bool vector(double snapshotsParam) { return snapshotsStep(snapshotsParam) == 3; }
inline double depth(double n) { return n * 2 - 1; }                 // -100..+100 %
inline double glideMs(double n) { return 500 * n * n; }             // 0..500 ms, 5 ms at 0.1
inline int sourceIndex(double n) { return int(std::round(std::clamp(n, 0., 1.) * (MorphHostSourceCount - 1))); }

// ---------------------------------------------------------------- plan
// One row per morphed parameter, with values resolved for every point:
// a point that does not hold the parameter inherits the previous point.
struct Plan {
  int rows = 0, pointCount = 2; bool xy = false;
  std::array<uint16_t, MaxEntries> id{};
  std::array<Kind, MaxEntries> kinds{};
  std::array<uint8_t, MaxEntries> explicitMask{}; // bit k: point k (1..3) holds a value
  std::array<std::array<double, MaxPoints>, MaxEntries> raw{};   // explicit values (col 0 = A)
  std::array<std::array<double, MaxPoints>, MaxEntries> value{}; // resolved
  std::array<int16_t, Count> rowOf{};
  void resolve(int r) {
    value[r][0] = raw[r][0];
    for(int k = 1; k < MaxPoints; ++k) value[r][k] = (explicitMask[r] >> k) & 1 ? raw[r][k] : value[r][xy ? 0 : k - 1];
  }
  void build(const Set &s, int pointsInUse, const double *base, bool vectorXY = false) {
    rows = 0; xy = vectorXY; pointCount = xy ? MaxPoints : std::clamp(pointsInUse, 2, MaxPoints); rowOf.fill(-1);
    for(int o = 0; o < pointCount - 1; ++o) {
      const auto &ov = s.overlays[o];
      for(int i = 0; i < ov.count; ++i) {
        int pid = ov.entries[i].id, r = rowOf[pid];
        if(r < 0) { r = rows++; rowOf[pid] = int16_t(r); id[r] = uint16_t(pid); kinds[r] = kind(pid); explicitMask[r] = 0; raw[r][0] = base[pid]; }
        raw[r][o + 1] = ov.entries[i].value; explicitMask[r] |= uint8_t(1u << (o + 1));
      }
    }
    for(int r = 0; r < rows; ++r) resolve(r);
  }
  bool morphed(int pid) const { return pid >= 0 && pid < Count && rowOf[pid] >= 0; }
  void setBase(int pid, double v) { int r = rowOf[pid]; if(r >= 0) { raw[r][0] = v; resolve(r); } }
  // Value of row r at shaped position p (0..1). Discrete rows use `discreteP`.
  double at(int r, double p, double discreteP, int policy) const {
    const int segments = pointCount - 1;
    if(kinds[r] == Kind::Discrete) {
      if(policy == HoldA) return value[r][0];
      double seg = discreteP * segments; int k = std::min(int(seg), segments - 1); double t = seg - k;
      return t < .5 ? value[r][k] : value[r][k + 1];
    }
    double seg = p * segments; int k = std::min(int(seg), segments - 1); double t = seg - k;
    return value[r][k] * (1 - t) + value[r][k + 1] * t; // exact at t = 0 and t = 1
  }
  // VECTOR XY: bilinear blend of the corners, exact at each corner. Discrete rows
  // keep A (HOLD A) or take the nearest corner of (dx, dy).
  double atXY(int r, double x, double y, double dx, double dy, int policy) const {
    const auto &v = value[r];
    if(kinds[r] == Kind::Discrete) return policy == HoldA ? v[0] : v[(dx < .5 ? 0 : 1) + (dy < .5 ? 0 : 2)];
    const double bottom = v[0] * (1 - x) + v[1] * x, top = v[2] * (1 - x) + v[3] * x;
    return bottom * (1 - y) + top * y;
  }
  double value2(int r, double p, double q, double dp, double dq, int policy) const { return xy ? atXY(r, p, q, dp, dq, policy) : at(r, p, dp, policy); }
};

// ---------------------------------------------------------------- sources
// Values the processor already knows, in the engine's own units.
struct Inputs {
  double wheel = 0, pressure = 0, bend = .5, expression = DefaultMidiExpression;   // normalized 0..1
  double lfo[4]{};                                             // engine LFO outputs (bipolar or unipolar)
  double velocity = 0, key = 0, random = 0;                    // newest note, 0..1 (per-voice in M2)
  double eg[2]{};                                              // newest voice, 0..1 (M2; 0 until then)
  double arp[2]{};                                             // ARP mod lanes A, B (-1..1)
};
inline double sourceValue(int src, const Inputs &in) {
  switch(src) {
    case Wheel: return in.wheel; case PressureSource: return in.pressure; case Bend: return in.bend * 2 - 1;
    case Expression: return in.expression;
    case Lfo1: case Lfo2: case Lfo3: case Lfo4: return in.lfo[src - Lfo1];
    case Velocity: return in.velocity; case KeySource: return in.key; case NoteRandom: return in.random;
    case Eg1: return in.eg[0]; case Eg2: return in.eg[1];
    case ArpModA: return in.arp[0]; case ArpModB: return in.arp[1];
    default: return 0;
  }
}

// ---------------------------------------------------------------- runtime
// Processor-thread object. Engine needs: double state[], set(int,double).
class Runtime {
public:
  // Install a new Set (patch load, editor edit). `engineState` is the engine's
  // current state; morphed ids in it may hold morphed values, so host values
  // are taken from `hostState` (the values the host/patch defines).
  template<class E> void install(const Set &s, const double *hostState, E &engine) {
    // Restore previously morphed parameters to their host values first.
    if(active) for(int r = 0; r < plan.rows; ++r) engine.set(plan.id[r], hostState[plan.id[r]]);
    for(int i = 0; i < Count; ++i) host[i] = hostState[i];
    set = s; rebuild(); dirty = true; latched = -1;
    if(active) tick(engine, lastInputs, true);
  }
  bool isActive() const { return active; }
  // CC11 is live across editor patch changes. Full host recall starts a new performance.
  double expression() const { return lastInputs.expression; }
  void resetExpression() { lastInputs.expression = DefaultMidiExpression; }
  // Host or patch write. Returns true if the Runtime consumed it (the caller
  // must not forward it to the engine).
  template<class E> bool write(int id, double v, E &engine) {
    if(id == MidiExpression) {
      if(valid(v)) lastInputs.expression = v;
      return true;
    }
    if(id < 0 || id >= Count || !valid(v)) return false;
    host[id] = stepped(id, v);
    if((id >= MorphFirst && id < MorphEnd)||morphSourceExtension(id)) {
      if(morphBaseSource(id)){host[morphExtensionId(id)]=0;engine.set(morphExtensionId(id),0);}
      engine.set(id, v); // stored like any parameter; nothing in the engine reads it
      if(id == MorphSnapshots) {
        // Rebuilding for fewer points may remove a row. Restore its host
        // value immediately; otherwise the engine and publish/save would
        // retain the last morphed value as if it were the new base. Keep
        // surviving rows where they are until the ordinary next tick.
        const int previousRows = plan.rows;
        const auto previousIds = plan.id;
        rebuild();
        for(int r = 0; r < previousRows; ++r) {
          int pid = previousIds[r];
          if(!plan.morphed(pid)) engine.set(pid, host[pid]);
        }
      }
      dirty = true; return true;
    }
    if(!active || !plan.morphed(id)) return false;
    plan.setBase(id, host[id]);
    // Apply now (same sample as an unmorphed write would) at the current position.
    const int r = plan.rowOf[id];const double value=atAppliedPosition(r);last[r]=value;engine.set(id,value);return true;
  }
  // Preview the effective value of a valid host-base write without modifying
  // the live engine, host baseline, or MORPH position. Audio-thread-only, one
  // fixed row: used while precomputing an ARP slot transition later in a chunk.
  double previewBaseWrite(int id,double v){
    v=stepped(id,v);if(!active||!plan.morphed(id))return v;
    const int r=plan.rowOf[id];const double previous=plan.raw[r][0];
    plan.setBase(id,v);const double value=atAppliedPosition(r);plan.setBase(id,previous);return value;
  }
  // Value to publish/save for id (host value while morphed).
  double hostValue(const double *engineState, int id) const {
    if(id == MidiExpression) return expression();
    return active && plan.morphed(id) ? host[id] : engineState[id];
  }
  template<class S> void publish(S &state) const { if(active) for(int r = 0; r < plan.rows; ++r) state[plan.id[r]] = host[plan.id[r]]; }
  template<class E> Inputs inputs(const E &engine) const {
    Inputs in;
    in.wheel = engine.state[31]; in.pressure = engine.state[Pressure]; in.bend = engine.state[30];
    in.expression = expression();
    for(int l = 0; l < 4; ++l) in.lfo[l] = engine.morphLfo(l);
    in.arp[0] = engine.arpMod(0); in.arp[1] = engine.arpMod(1);
    if(wantsEnvelope()) { in.eg[0] = engine.morphEnvelope(0); in.eg[1] = engine.morphEnvelope(1); }
    in.velocity = lastInputs.velocity; in.key = lastInputs.key; in.random = lastInputs.random;
    return in;
  }
  // The voice trigger reads discrete parameters immediately. Latch each emitted
  // note in output order, without advancing continuous controls or their clock.
  template<class E> void noteOn(double velocity, int key, double random, E &engine) {
    if(!valid(velocity) || key < 0 || key > 127 || !valid(random)) return;
    lastInputs.velocity = velocity; lastInputs.key = key / 127.; lastInputs.random = random;
    if(!active || int(std::round(host[MorphSwitch] * 2)) != AtNoteOn) { noteEvent = true; return; }
    const bool edit = isAuditioning();
    double x = smoothed, y = smoothedY;
    if(edit || (host[MorphGlide] == 0 && !isHolding() && !impulseActive)) {
      // In EDIT or with no glide, a note sees the current instant's controls,
      // including its own velocity/key/random and the ARP outputs preceding it.
      const auto target = targetPosition(edit ? lastInputs : inputs(engine));
      x = target[0]; y = target[1];
    }
    // A gliding note uses the already-applied position. Only a scheduled tick
    // can advance it. Store the shaped coordinates so later curve edits cannot
    // select a different switch value before the next note.
    const int c = int(std::round(host[MorphCurve] * 3));
    const double dx = edit ? x : curve(c, x), dy = edit ? y : curve(c, y);
    noteEvent = false;
    if(!dirty && latched >= 0 && dx == latchedPosition && dy == latchedY) return;
    latchedPosition = dx; latchedY = dy; latched = 1;
    for(int r = 0; r < plan.rows; ++r) if(plan.kinds[r] == Kind::Discrete) {
      const double v = plan.value2(r, 0, 0, dx, dy, AtNoteOn);
      if(v != last[r]) { engine.set(plan.id[r], v); last[r] = v; }
    }
  }
  // Call every TickSamples rendered samples, independent of host block size. Writes only rows whose
  // value changed; skips everything while the position is still.
  template<class E> void tick(E &engine, const Inputs &in, bool force = false) {
    lastInputs.wheel = in.wheel; lastInputs.pressure = in.pressure; lastInputs.bend = in.bend; lastInputs.expression = in.expression;
    for(int l = 0; l < 4; ++l) lastInputs.lfo[l] = in.lfo[l];
    lastInputs.eg[0] = in.eg[0]; lastInputs.eg[1] = in.eg[1]; lastInputs.arp[0] = in.arp[0]; lastInputs.arp[1] = in.arp[1];
    if(!active) return;
    const auto position = targetPosition(lastInputs);
    const double target = position[0], targetY = position[1];
    const bool auditioning = isAuditioning(), holding = isHolding();
    if(holding) impulseActive = true;
    double ms = glideMs(host[MorphGlide]);
    if(impulseActive) { ms = std::max(ms, impulseMs()); if(!holding && std::abs(target - smoothed) < 1e-6 && std::abs(targetY - smoothedY) < 1e-6) impulseActive = false; }
    if(ms <= 0 || force || auditioning) { smoothed = target; smoothedY = targetY; }
    else {
      double c = 1 - std::exp(-TickSamples * 1000. / (ms * sampleRate));
      smoothed += (target - smoothed) * c; if(std::abs(target - smoothed) < 1e-9) smoothed = target;
      smoothedY += (targetY - smoothedY) * c; if(std::abs(targetY - smoothedY) < 1e-9) smoothedY = targetY;
    }
    const int policy = int(std::round(host[MorphSwitch] * 2));
    if(auditioning && (latchedPosition != smoothed || latchedY != smoothedY)) noteEvent = true;
    if(!dirty && !noteEvent && latched >= 0 && smoothed == applied && smoothedY == appliedY) return;
    // Auditioned snapshots are exact: the curve is skipped at snapshot points.
    const int c = int(std::round(host[MorphCurve] * 3));
    const double p = auditioning ? smoothed : curve(c, smoothed), q = auditioning ? smoothedY : curve(c, smoothedY);
    if(noteEvent || latched < 0) { latchedPosition = p; latchedY = q; latched = 1; noteEvent = false; dirty = true; }
    const double dp = policy == AtNoteOn ? latchedPosition : p, dq = policy == AtNoteOn ? latchedY : q;
    for(int r = 0; r < plan.rows; ++r) {
      double v = plan.value2(r, p, q, dp, dq, policy);
      if(v != last[r] || dirty) { engine.set(plan.id[r], v); last[r] = v; }
    }
    applied = smoothed; appliedY = smoothedY; dirty = false;
  }
  double position() const { return active ? smoothed : 0; }
  double positionY() const { return active && plan.xy ? smoothedY : 0; }
  bool isVector() const { return plan.xy; }
  // True when the selected source needs Inputs::eg (newest note's envelope).
  bool wantsEnvelope() const {
    const int s = effectiveMorphSource(host,MorphSource), y = plan.xy ? effectiveMorphSource(host,MorphYSource) : Off;
    return active && (s == Eg1 || s == Eg2 || y == Eg1 || y == Eg2);
  }
  // Snapshot index to audition exactly (0 = A ... 3 = D), an impulse HOLD
  // (MaxPoints + index: glide there over the IMPULSE time), or -1 for the live source.
  void setAudition(int point) { if(point != audition) { audition = point; dirty = true; } }
  void setTempo(double bpm) { tempo = std::isfinite(bpm) && bpm > 0 ? bpm : 120; }
  // IMPULSE: 4/1 .. 1/128 of a whole note at the host tempo.
  double impulseMs() const {
    constexpr double wholes[] = {4, 2, 1, .5, .25, .125, 1. / 16, 1. / 32, 1. / 64, 1. / 128};
    return wholes[std::clamp(int(std::round(host[MorphImpulse] * 9)), 0, 9)] * 4 * 60000 / tempo;
  }
  void setSampleRate(double sr) { sampleRate = sr > 0 ? sr : 48000; }
  const Plan &currentPlan() const { return plan; }
  const Set &currentSet() const { return set; }
private:
  bool isAuditioning() const { return audition >= 0 && audition < plan.pointCount; }
  bool isHolding() const { return audition >= MaxPoints && audition - MaxPoints < plan.pointCount; }
  std::array<double,2> targetPosition(const Inputs &in) const {
    const int corner = isAuditioning() ? audition : isHolding() ? audition - MaxPoints : -1;
    if(corner >= 0) {
      if(plan.xy) return {double(corner & 1), double(corner >> 1)};
      return {double(corner) / (plan.pointCount - 1), 0};
    }
    auto axis = [&](int position, int source) {
      double v = sourceValue(effectiveMorphSource(host,source),in);
      if(!std::isfinite(v)) v = 0;
      return std::clamp(host[position] + depth(host[MorphDepth]) * v, 0., 1.);
    };
    return {axis(MorphPosition,MorphSource), plan.xy ? axis(MorphYPosition,MorphYSource) : 0.};
  }
  double atAppliedPosition(int r)const{
    const int c=int(std::round(host[MorphCurve]*3)),policy=int(std::round(host[MorphSwitch]*2));
    const double p=curve(c,applied<0?0:applied),dp=policy==AtNoteOn?latchedPosition:p;
    const double q=curve(c,appliedY),dq=policy==AtNoteOn?latchedY:q;
    return plan.value2(r,p,q,dp,dq,policy);
  }
  void rebuild() {
    plan.build(set, points(host[MorphSnapshots]), host.data(), vector(host[MorphSnapshots])); active = plan.rows > 0;
    for(int r = 0; r < plan.rows; ++r) last[r] = std::nan("");
    dirty = true;
  }
  Set set{}; Plan plan{};
  std::array<double, Count> host{};
  std::array<double, MaxEntries> last{};
  Inputs lastInputs{};
  double smoothed = 0, applied = -1, latchedPosition = 0, sampleRate = 48000;
  double smoothedY = 0, appliedY = 0, latchedY = 0;
  double tempo = 120;
  int latched = -1, audition = -1; bool active = false, dirty = false, noteEvent = false, impulseActive = false;
};
} // namespace xs::morph
