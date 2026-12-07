// GPL-2.0-or-later. Xsynth 2000 ARP: pattern arpeggiator / step sequencer engine (rev 2, after review).
// Header-only, no allocation, no per-voice cost. Design: docs/ARP-DESIGN.md, review: docs/ARP-REVIEW-2026-12-06.md.
//
// Timing model (TECH-WIKI midi notes): every event time is an absolute song position in PPQ
// (host position, or an internal clock while the host is stopped). Inside a block it becomes a
// sample offset with ceil(), so step k lands on ceil(k * stepSamples) whatever the block sizes.
// Small differences between the host position and our extrapolation (tempo ramps, tick rounding,
// jitter) only re-anchor the clock; only a real seek or loop wrap (more than one step, or going
// backwards) releases notes and lines the pattern up again. At the same sample note-offs go
// before note-ons. Output is sorted without allocation.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include "ArpChords.h"
#include "ArpRate.h"

namespace xs::arp {

// Stable insertion sort for bounded audio-thread arrays. Unlike std::stable_sort,
// it cannot allocate, and equal keys retain the host's original event order.
template<class It,class Before> inline void stableSort(It first,It last,Before before) {
  if(first==last)return;
  for(auto i=first+1;i!=last;++i){
    auto value=*i;auto j=i;
    while(j!=first&&before(value,*(j-1))){*j=*(j-1);--j;}
    *j=value;
  }
}

inline constexpr int MaxSteps = 32, MaxHeld = 16, MaxPool = 32, MaxSeq = 256, MaxPending = 512;   // MaxPool: held keys after chord mode
inline constexpr int MaxPhysicalKeys = 256; // bounded host identities, independent from the distinct-pitch ARP pool
inline constexpr int UserChords = chords::UserSlots;
inline constexpr int MinPitch = 21, MaxPitch = 96;   // ExpandedEngine::note() range

enum class State : uint8_t { Off, On, Latch };
enum class Order : uint8_t { Up, Down, UpDown, UpDownIncl, DownUp, Played, Random, RandomOnce, Walk,
                             Converge, Diverge, Thumb, Pinky, Chord, Seq, Count };
// Octaves: UP (default) spreads the chord over the whole octave range and the order runs over that
// range (DOWN over 2 octaves comes down from the top). DOWN, UP-DOWN and ALTERNATE are explicit
// octave orders: one pass of the order per octave, octaves in that order (ALTERNATE: each note in
// every octave before the next note).
enum class OctOrder : uint8_t { Up, Down, UpDown, Alternate };
enum class VelSource : uint8_t { Pattern, Played, Mix };
enum class Restart : uint8_t { Key, Bar, Song };
enum class Cond : uint8_t { Always, Ratio, First, NotFirst, Pre, NotPre, Fill, NotFill, Held, Hard };
enum class Dir : uint8_t { Fwd, Rev, Pendulum, Random };
enum class Scale : uint8_t { Off, Major, Minor, Dorian, Phrygian, Lydian, Mixolydian, Locrian, HarmonicMinor, MelodicMinor,
                            PentaMajor, PentaMinor, Blues, WholeTone, Hirajoshi, Count };
// 12-bit masks, bit k = semitone k above the root is in the scale
inline constexpr uint16_t ScaleMask[] = {0xFFF, 0xAB5, 0x5AD, 0x6AD, 0x5AB, 0xAD5, 0x6B5, 0x56B, 0x9AD, 0xAAD, 0x295, 0x4A9, 0x4E9, 0x555, 0x18D};
static_assert(sizeof(ScaleMask) / sizeof(ScaleMask[0]) == int(Scale::Count), "every scale has a mask");
inline constexpr const char *ScaleNames[] = {"CHROMATIC", "MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYDIAN", "LOCRIAN",
                                             "HARM MINOR", "MEL MINOR", "PENTA MAJOR", "PENTA MINOR", "BLUES", "WHOLE TONE", "HIRAJOSHI"};
enum Lane : int { Trig, Vel, Gate, Prob, CondLane, Ratch, Note, ModA, ModB, LaneCount };

inline constexpr const char *OrderNames[] = {"UP", "DOWN", "UP-DOWN", "UP-DN INCL", "DOWN-UP", "AS PLAYED", "RANDOM",
                                             "RANDOM ONCE", "WALK", "CONVERGE", "DIVERGE", "THUMB", "PINKY", "CHORD", "SEQ"};
static_assert(sizeof(OrderNames) / sizeof(OrderNames[0]) == int(Order::Count), "every order has a name");

struct Step {
  bool on = true;
  bool tie = false;             // the note lasts to the end of the next step, which does not retrigger
                                // (GUI: dragging GATE past 100 % sets TIE)
  uint8_t vel = 100;            // 1..127
  uint8_t gate = 50;            // % of the step, 1..100 (200 accepted for legato overlap)
  uint8_t prob = 100;           // %, 0..100
  Cond cond = Cond::Always;
  uint8_t a = 1, b = 1;         // Ratio a:b (1 <= a <= b <= 8); Held: a = minimum held keys
  uint8_t ratch = 1;            // 1..8 hits in the step
  int8_t ratchVel = 0;          // velocity ramp over the hits, -100..100 %: the last hit is vel * (1 + ramp)
  int8_t ratchPitch = 0;        // pitch climb per hit, semitones -12..12 (snapped to the scale when SCALE is on)
  uint8_t ratchProb = 100;      // chance of each hit after the first, %
  bool accent = false;          // louder (Settings::accent) and flagged for the host (filter envelope punch)
  bool slide = false;           // held into the next step, which glides to its pitch (legato, Out::Glide)
  int8_t nudge = 0;             // micro-timing in 1/48 of the step, -23..23 (TRIG lane)
  int8_t note = 0;              // semitones (-24..24), scale degrees with Settings::degrees, or note index in SEQ
  int8_t modA = 0, modB = 0;    // -100..100
};

struct Pattern {
  std::array<Step, MaxSteps> steps{};
  uint8_t length = 16;                         // 1..32: TRIG lane length
  std::array<uint8_t, LaneCount> laneLen{};    // 0 = follow length (polymeter when set)
  std::array<Dir, LaneCount> laneDir{};
  // How the pattern plays. Loading a pattern applies these unless "keep my settings" is on.
  struct Play {
    bool valid = false; Order order = Order::Up; uint8_t octaves = 1; OctOrder octOrder = OctOrder::Up;
    float stepBeats = .25f, gate = 1, swing = .5f; VelSource velocity = VelSource::Pattern;
  } play;
  int len(int lane) const { int l = laneLen[lane] ? laneLen[lane] : length; return std::clamp(l, 1, MaxSteps); }
};

// A queued A-D request already owns the next authored loop boundary. The
// preview may change the notes inside that loop if its trigger clock agrees.
inline bool preservesQueuedGrid(const Pattern& authored,const Pattern& candidate,bool keep) {
  if(!keep && candidate.play.valid) return false;
  const int length=authored.len(Trig);
  if(candidate.len(Trig)!=length) return false;
  for(int i=0;i<length;++i){
    const int nudge=authored.steps[i].nudge;
    if(candidate.steps[i].nudge!=nudge) return false;
    if(nudge && candidate.laneDir[Trig]!=authored.laneDir[Trig]) return false;
  }
  return true;
}

// Immutable preset data; the active slot is the separately saved ArpSlot host parameter.
struct UserChordMemory {
  uint8_t count = 0;
  std::array<int8_t, chords::MaxNotes> intervals{};
};
struct Patch {
  std::array<Pattern, 4> slots{};
  std::array<UserChordMemory, UserChords> chords{};
  bool keepSettings = false;
};

struct Settings {
  State state = State::Off;
  Order order = Order::Up;
  int octaves = 1;                 // 1..4
  OctOrder octOrder = OctOrder::Up;
  double stepBeats = .25;          // quarter notes per step (1/16 = .25)
  double gate = 1;                 // global gate scale, .01..2
  double swing = .5;               // .5 .. .75: share of a step pair taken by the first (even) step
  double chance = 1;               // global probability scale 0..1
  VelSource velocity = VelSource::Pattern;
  Restart restart = Restart::Key;
  bool fill = false;
  int transpose = 0;
  uint32_t seed = 0x2000;
  int hardVelocity = 100;          // HARD condition threshold (1..127), compared with the hardest held key
  double freeBpm = 120;            // clock when the host gives no tempo
  double collectMs = 15;           // chord spread window after the first key (KEY start)
  double accent = .5;              // accent: velocity moves this share of the way to 127
  Scale scale = Scale::Off; int scaleRoot = 0;   // scale lock: every note snaps to the scale (0 = C)
  bool degrees = false;            // NOTE lane counts scale degrees instead of semitones (needs a scale)
  bool restAdvance = false;        // rests consume a note of the chord (the phrase shifts against the rhythm)
  // Chord mode: every held key becomes a chord, and the chord notes are the arp's note pool.
  // chord: -1 off, 0..chords::Count-1 the factory table, chords::Count + k user slot k (LEARN).
  // SCALE mode uses chordShape (chords::Shapes) built from the scale lock (Major on scaleRoot when the lock is off).
  int chord = -1; chords::Mode chordMode = chords::Mode::Fixed; int chordShape = 1;
  chords::Voicing chordVoice = chords::Voicing::Close; int chordInv = 0;
  // Normalized matrix amounts. Only start/seek and committed pair downbeats
  // interpret them, so an LFO does not quantize the rate on every audio sample.
  double matrixRateOffset = 0., matrixSwingOffset = 0.;
  bool timingRequested() const { return matrixRateOffset != 0. || matrixSwingOffset != 0.; }
};

// Optional host bridge: resolve saved playing values before the first step
// on the new grid (standalone users do not need a hook).
struct SlotHook {
  void* context=nullptr;
  void (*resolve)(void*,int offset,int slot,const Pattern::Play*,const Settings&,Settings&)=nullptr;
};

struct Clock {
  double bpm = 0; bool playing = false; double ppq = 0; bool ppqValid = false; double sampleRate = 48000;
  bool valid = true;               // false: the host sent no process context this block (keep extrapolating)
  double barPpq = 0; bool barValid = false;   // ProcessContext::barPositionMusic
  int sigNum = 4, sigDen = 4; bool sigValid = true; // time signature; false keeps last valid meter
};
inline double effectiveBpm(double bpm,double fallback) {
  if(std::isfinite(bpm)&&bpm>0)return bpm;
  return std::isfinite(fallback)&&fallback>0?fallback:120.;
}
// Host PPQ is reported for the block start, not each internal chunk.
inline Clock offsetClock(Clock c,int offset,double fallback){
  if(c.ppqValid&&std::isfinite(c.ppq))c.ppq+=offset*effectiveBpm(c.bpm,fallback)/(60.*c.sampleRate);
  return c;
}
struct Input {
  enum Kind : uint8_t { Note, Sustain, Panic }; // host input overflow: exact-sample safety panic
  int offset; uint8_t pitch; bool down; float velocity; int32_t noteId = -1; Kind kind = Note; uint8_t channel = 0; // Sustain: down = pedal
};
// Validate signed host addresses before narrowing to Input. Note-off velocity is unused.
inline bool validNoteAddress(int pitch,int channel){return pitch>=0&&pitch<128&&channel>=0&&channel<16;}
inline bool validNoteVelocity(float velocity){return velocity>=0.f&&velocity<=1.f;} // rejects NaN and infinity
inline bool validNoteInput(const Input&input){return validNoteAddress(input.pitch,input.channel)&&(!input.down||validNoteVelocity(input.velocity));}
struct Out {
  enum Kind : uint8_t { NoteOff, NoteOn, ModA, ModB, ToDirect, Panic }; // pedal transfer barrier, before direct MIDI
  enum Flag : uint8_t { Accent = 1, Glide = 2, KeepPitch = 4 }; // direct off: another key of this pitch remains held
  int offset; Kind kind; uint8_t pitch; float value; int32_t noteId = -1;   // value: velocity 0..1 or mod -1..1
  uint8_t flags = 0; // NoteOn: Accent, Glide; direct NoteOff: KeepPitch
  uint8_t channel = 0; // original channel for direct notes
};
// Largest block the caller should hand in so the output never overflows: run in chunks of <= 64 samples
// and give out[] at least MinOutCapacity entries.
// Up to 512 host inputs can each retrigger a positive ID (off+on), plus
// 256 replayed identities, a panic's releases and generated note/mod events.
inline constexpr int MinOutCapacity = 2048;

// Stateless hash: probability and random choices are a function of (seed, step, salt), so a
// render is identical every time, also after seeks and loop jumps.
inline uint32_t hash(uint32_t seed, int64_t g, uint32_t salt) {
  uint64_t z = (uint64_t(seed) << 32 ^ uint64_t(g) * 0x9E3779B97F4A7C15ull) + salt * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; z ^= z >> 31;
  return uint32_t(z);
}
inline double unit(uint32_t h) { return (h >> 8) * (1.0 / 16777216.0); }

class Engine {
 public:
  Settings settings;
  Pattern pattern;                       // the playing pattern; edit it directly
  std::array<Pattern, 4> slots{};        // A..D; the playing one is copied back when another is chosen
  bool keepSettings = false;             // pattern changes keep order, rate, octaves, gate, swing, velocity

  // Switch to slot k at the end of the running loop (TRIG lane), or at once when stopped or now = true.
  void selectSlot(int k, bool now = false) {
    if(k<0||k>=int(slots.size())) return;
    queuedSlot=k==curSlot?-1:k;
    slotNow=now&&queuedSlot>=0;
    if(queuedSlot>=0&&previewWanted&&!preservesQueuedGrid(slots[curSlot],previewPattern,keepSettings))
      previewSlot(curSlot,nullptr);
  }
  void setSlotHook(SlotHook hook) { slotHook=hook; }
  int slot() const { return curSlot; }
  int queued() const { return queuedSlot; }
  // Load a pattern (browser): applies its play settings unless keepSettings.
  void load(const Pattern &p) { pattern = p; applyPlay(); }

  // The browser borrows only the sounding slot. The durable pattern stays in
  // slots[] and a queued host switch retains ownership of its destination.
  bool previewSlot(int target,const Pattern* candidate) {
    if(candidate) {
      if(target!=curSlot) return false;
      if(queuedSlot>=0&&!preservesQueuedGrid(authoredPattern(curSlot),*candidate,keepSettings)){
        if(previewWanted||previewPlaying){previewWanted=false;browserChange=true;}
        return false;
      }
      if(!previewWanted&&!previewPlaying&&!patternEditPending&&!browserChange)slots[curSlot]=pattern;
      previewPattern=*candidate;previewWanted=true;
    } else {
      if(!previewWanted&&!previewPlaying) return true;
      previewWanted=false;
    }
    browserChange=true;
    return true;
  }
  void loadSlot(int target,const Pattern& value){
    if(target<0||target>=int(slots.size()))return;
    slots[target]=value;
    if(target==curSlot){previewWanted=false;browserChange=true;}
  }
  using PreviewSettingsHook=void(*)(void*,const Pattern::Play&,Settings&);
  void setPreviewSettingsHook(void* context,PreviewSettingsHook fn){previewContext=context;previewHook=fn;}

  // Preset restore runs on audio with validated immutable data. No allocations.
  // The host's PARM settings are authoritative; do not apply the pattern's play settings here.
  void restorePatch(const Patch &saved, int activeSlot) {
    previewWanted=previewPlaying=browserChange=false;
    slots = saved.slots; curSlot = std::clamp(activeSlot, 0, int(slots.size()) - 1);
    pattern = slots[curSlot]; queuedSlot = -1; slotNow = false; patternEditPending=false; keepSettings = saved.keepSettings;
    for(int k = 0; k < UserChords; ++k)
      setUserChord(k, saved.chords[k].intervals.data(), saved.chords[k].count);
    dirty = true; panic();
  }
  // Live editor sends a validated immutable pattern, not a preset reload.
  // Inactive slots are immediately authored; an active edit keeps the already
  // scheduled step, gates, ratchets, held keys and transport position intact.
  void editSlot(int slot,const Pattern&edited){
    if(slot<0||slot>=int(slots.size()))return;
    slots[slot]=edited;
    if(slot==curSlot){
      if(previewWanted||previewPlaying){previewWanted=false;browserChange=true;}
      patternEditPending=true;if(!run&&!browserChange)commitPatternEdit();
    }
  }
  const Pattern&authoredPattern(int slot)const {return slot==curSlot&&!patternEditPending&&!previewPlaying&&!browserChange?pattern:slots[slot];}
  bool editPending()const{return patternEditPending;}
  // A snapshot includes accepted but not yet played active edits.
  Patch patch() const {
    Patch result; result.slots = slots; if(!patternEditPending&&!previewPlaying&&!browserChange)result.slots[curSlot] = pattern; result.keepSettings = keepSettings;
    for(int k = 0; k < UserChords; ++k) {
      result.chords[k].count = uint8_t(user[k].n);
      std::copy_n(user[k].iv, user[k].n, result.chords[k].intervals.begin());
    }
    return result;
  }

  // Panic (AllNotesOff, AllSoundsOff, setActive, setProcessing, preset load): applied at the start
  // of the next process() call, which releases everything and forgets all keys.
  void panic() { panicRequest = true; }
  // Read-outs for the editor (copy them out of the audio thread with an atomic).
  int playingStep() const { return lastTrig; }
  bool running() const { return run; }
  bool enteringDirect() const { return settings.state == State::Off && prevState != State::Off; }
  int heldCount() const { return nHeld; }
  // Capture only physically held distinct pitches, not latched or sustained
  // notes. Reject an overfull chord instead of silently dropping pitches.
  UserChordMemory heldChord() const {
    UserChordMemory captured;
    if(nPhysical<2||nPhysical>chords::MaxNotes)return captured;
    int low=-1;
    for(int q=0;q<128;++q)if(physical[q]){
      if(low<0)low=q;
      captured.intervals[captured.count++]=int8_t(q-low);
    }
    return captured;
  }
  uint64_t heldChordRevision()const{return physicalRevision;}
  // LEARN: store the keys held right now (2..7 notes) as user chord k (0..UserChords-1), relative to the lowest.
  bool learn(int k) {
    if(k < 0 || k >= UserChords) return false;
    int8_t iv[chords::MaxNotes]; int n = 0, low = -1;
    for(int q = 0; q < 128 && n < chords::MaxNotes; ++q) if(physical[q]) { if(low < 0) low = q; iv[n++] = int8_t(q - low); }
    if(n < 2) return false;
    auto &u = user[k]; u = chords::Def{UserNames[k], chords::Group::Count, int8_t(n), {}};
    for(int i = 0; i < n; ++i) u.iv[i] = iv[i];
    dirty = true; return true;
  }
  // Restore user chords from the patch (intervals from the lowest note; n = 0 clears the slot).
  void setUserChord(int k, const int8_t *iv, int n) {
    if(k < 0 || k >= UserChords) return;
    n = std::clamp(n, 0, chords::MaxNotes);
    auto &u = user[k]; u = chords::Def{UserNames[k], chords::Group::Count, int8_t(n), {}};
    for(int i = 0; i < n; ++i) u.iv[i] = int8_t(std::clamp<int>(iv[i], 0, 127));
    std::sort(u.iv, u.iv + n); dirty = true;
  }
  const chords::Def &userChord(int k) const { return user[std::clamp(k, 0, UserChords - 1)]; }
  int dropped() const { return droppedEvents; }   // events refused for lack of room (tests)

  // One audio block. Inputs sorted by offset. Returns the number of events written to out, sorted by
  // offset, note-offs first at equal offsets. Pass-through when the arp is off.
  int process(const Clock &c, int n, const Input *in, int inCount, Out *out, int cap) {
    o = out; oc = 0; ocap = cap; cursor = 0;panicSlotReserved=false;
    // A pathological MIDI burst may also fill the output list; always preserve
    // capacity for the safety marker so the host engine can clear every voice.
    if(cap>0)for(int i=0;i<inCount;++i)if(in[i].kind==Input::Panic){--ocap;panicSlotReserved=true;break;}
    if(panicRequest) doPanic();
    const double bpm = effectiveBpm(c.bpm,settings.freeBpm);
    pps = bpm / (60. * c.sampleRate); bpmNow = bpm;
    if(c.valid&&c.sigValid&&c.sigDen>0&&c.sigNum>0)beatsPerBar=c.sigNum*4.0/c.sigDen;
    if(c.barValid && std::isfinite(c.barPpq)) { barPpq = c.barPpq; barKnown = true; }
    if(n > 0 && c.valid) clock(c);
    // KEEP can be unlocked after a grid-safe audition started.
    if(queuedSlot>=0&&previewWanted&&!keepSettings&&previewPattern.play.valid)
      previewSlot(curSlot,nullptr);
    const bool changed=browserChange;
    if(changed){
      pattern=previewWanted?previewPattern:slots[curSlot];
      previewPlaying=previewWanted;patternEditPending=false;browserChange=false;
      dirty=true;
    }
    if(previewPlaying&&!keepSettings&&pattern.play.valid){
      hostPlay=settings;temporaryPlay=true;
      if(previewHook)previewHook(previewContext,pattern.play,settings);
      else{
        applyPlay(pattern.play);
        const int division=slotRateIndex(pattern.play.stepBeats);
        if(division>=0)settings.stepBeats=ArpRateBeats[division];
      }
    }
    if(changed&&run&&settings.state!=State::Off)alignBrowserGrid();
    stateChange();
    if(!run)commitPatternEdit();
    if(queuedSlot >= 0 && (!run || slotNow)) switchSlot(0);
    if(settings.state != State::Off) { updateGridRequest(); checkSettings(); }
    if(n <= 0) {   // flush block: keys only, the clock does not move
      for(int i=0;i<inCount;++i){input(in[i],0);if(in[i].kind==Input::Panic)break;}
      if(queuedSlot>=0&&!run){switchSlot(0);checkSettings();}
      finish(); return oc;
    }
    int s0 = 0;
    for(int i = 0; i <= inCount; ++i) {
      const int s1 = i < inCount ? std::clamp(in[i].offset, 0, n - 1) : n;
      if(settings.state != State::Off) segment(s0, s1);
      if(i<inCount){
        input(in[i],s1);
        if(in[i].kind==Input::Panic)i=inCount-1;
        // Only after all same-sample notes/pedal events: a simultaneous key
        // replacement should not count as stopped merely due to event order.
        if(queuedSlot>=0&&!run&&(i+1>=inCount||std::clamp(in[i+1].offset,0,n-1)>s1)){
          switchSlot(s1);if(settings.state!=State::Off){updateGridRequest();checkSettings();}
        }
      }
      s0 = std::max(s0, s1);
    }
    pos += n * pps; expected = pos; prevN = n;
    finish();
    return oc;
  }

 private:
  struct Held { uint8_t pitch; float vel; uint32_t order; };
  struct Pending { double t; uint8_t pitch; bool on; float vel; uint8_t flags = 0; };
  std::array<Held, MaxHeld> held{}; int nHeld = 0; uint32_t serial = 0;
  std::array<uint8_t, 128> physical{}; std::array<float, 128> physVel{}; std::array<uint32_t, 128> physOrder{};
  struct PhysicalKey { uint8_t pitch,channel; int32_t hostId,voiceId; float vel; uint32_t order; bool passed=false; };
  std::array<PhysicalKey,MaxPhysicalKeys> keys{}; int keyCount=0;
  int32_t nextVoiceId=std::numeric_limits<int32_t>::max();
  int nPhysical = 0; bool sustain = false; uint64_t physicalRevision=0;
  std::array<uint8_t, MaxSeq> seq{}; std::array<float, MaxSeq> seqVel{}; int nSeq = 0; bool dirty = true;
  std::array<uint8_t, MaxPool> sorted{}; std::array<float, MaxPool> sortedVel{}; int nSorted = 0, passes = 1;
  std::array<Pending, MaxPending> pend{}; int nPend = 0;
  std::array<uint8_t, 128> sound{}; std::array<uint16_t,128> pass{}; int soundTotal = 0;
  std::array<uint8_t, MaxPool> tied{}; int nTied = 0; bool tieCarry = false;
  double pos = 0, expected = 0, pps = 1e-5, L = .25, anchor = 0, override = -1, beatsPerBar = 4, barPpq = 0;
  bool barKnown = false; double bpmNow = 120; int prevN = 0;
  bool pairClock = false;
  double committedSwing = .5;
  bool replayCollectedStep = false; // only a rolled-chord replay suppresses a second latch
  int64_t nextG = 0, gBegin = 0, notePos = 0, walk = 0;
  bool run = false, wasHost = false, prevCond = true, panicRequest = false, slideCarry = false, slotNow = false;
  int curSlot = 0, queuedSlot = -1; bool patternEditPending=false;
  Pattern previewPattern{};
  bool previewWanted=false,previewPlaying=false,temporaryPlay=false,browserChange=false;
  void* previewContext=nullptr;
  PreviewSettingsHook previewHook=nullptr;
  Settings hostPlay{};
  State prevState = State::Off;
  int lastTrig = -1, lastPitch = -1, droppedEvents = 0; float lastModA = 0, lastModB = 0; bool modSent = false;
  // chord-spread collect window after the first step
  double collectUntil = -1; int64_t collectG = 0, collectPos = 0;
  // settings signature: a change rebuilds the note list
  static constexpr const char *UserNames[UserChords] = {"USER 1", "USER 2", "USER 3", "USER 4", "USER 5", "USER 6", "USER 7", "USER 8"};
  std::array<chords::Def, UserChords> user{};
  int sChord = -1, sChordShape = 1, sChordInv = 0, sScaleRoot = 0; chords::Mode sChordMode = chords::Mode::Fixed; chords::Voicing sChordVoice = chords::Voicing::Close; Scale sScale = Scale::Off;
  Order sOrder = Order::Up; int sOct = 1; OctOrder sOctOrder = OctOrder::Up; uint32_t sSeed = 0;
  SlotHook slotHook{};
  Out *o = nullptr; int oc = 0, ocap = 0, cursor = 0; bool panicSlotReserved=false;

  static constexpr double EpsSamples = 1e-3;
  int sampleOf(double t) const { return int(std::ceil((t - pos) / pps - EpsSamples)); }
  double timeOf(int s) const { return pos + s * pps; }
  double tol() const { return EpsSamples * pps; }
  double nominal(int64_t g) const {
    const double swing = pairClock ? committedSwing : std::clamp(settings.swing, .5, .75);
    return anchor + g * L + ((g & 1) ? L * (2 * swing - 1) : 0.);
  }
  double start(int64_t g) const { return g == nextG && override >= 0 ? override : nominal(g); }
  double nudgeOf(int64_t g) const { return std::clamp<int>(at(Trig, g).nudge, -23, 23) / 48. * (nominal(g + 1) - nominal(g)); }
  double stepTime(int64_t g) const { return g == nextG && override >= 0 ? override : nominal(g) + nudgeOf(g); }

  // ---- output (bounded, allocation-free)
  bool emit(int off, Out::Kind k, uint8_t p, float v, int32_t id = -1, uint8_t flags = 0, uint8_t channel=0) {
    // keep room for the note-offs of everything that sounds, so a full buffer never strands a note
    const int need = k == Out::NoteOn ? 2 + soundTotal : 1;
    if(oc + need > ocap) { ++droppedEvents; return false; }
    o[oc++] = {off, k, p, v, id, flags, channel}; return true;
  }
  void finish() {
    endPreviewPlay();
    // insertion sort: offsets ascending, note-offs first at equal offsets, otherwise stable
    for(int i = 1; i < oc; ++i) {
      Out x = o[i]; int j = i - 1;
      // an off never moves before the on of its own pitch (a note can start and end on one sample)
      auto before = [](const Out &a, const Out &b) { return a.offset < b.offset || (a.offset == b.offset && a.kind == Out::NoteOff && b.kind != Out::NoteOff && b.kind != Out::ToDirect && b.kind != Out::Panic && !(b.kind == Out::NoteOn && b.pitch == a.pitch)); };
      while(j >= 0 && before(x, o[j])) { o[j + 1] = o[j]; --j; }
      o[j + 1] = x;
    }
  }
  void noteOff(int off, uint8_t p) { if(sound[p] && emit(off, Out::NoteOff, p, 0)) { --sound[p]; --soundTotal; } }
  void releaseAll(int off) {
    for(int p = 0; p < 128; ++p) while(sound[p]) { if(!emit(off, Out::NoteOff, uint8_t(p), 0)) break; --sound[p]; --soundTotal; }
    nPend = 0; nTied = 0; tieCarry = false; slideCarry = false; collectUntil = -1;
  }
  // A library replacement takes effect at a callback boundary. Preserve notes
  // and already scheduled ratchets, and choose the next legal onset on the
  // new grid. A SONG/BAR change never replays a step already in the past.
  void alignBrowserGrid(){
    const auto oldNext=nextG;
    bool reanchored=false;
    if(!pairClock){
      const double newRate=std::clamp(settings.stepBeats,1./64,4.);
      const double newSwing=std::clamp(settings.swing,.5,.75);
      if(settings.restart==Restart::Key){
        anchor+=nextG*(L-newRate);
      }else if(newRate!=L||newSwing!=committedSwing){
        anchor=settings.restart==Restart::Bar?barStart(pos):0.;
        reanchored=true;
        nextG=std::max<int64_t>(0,int64_t(std::floor((pos-anchor)/newRate))-1);
        override=-1;
      }
      L=newRate;committedSwing=newSwing;
    }
    while(stepTime(nextG)<pos-tol()){++nextG;override=-1;}
    if(reanchored)gBegin+=nextG-oldNext;
  }
  void endPreviewPlay() {
    if(!temporaryPlay)return;
    settings.order=hostPlay.order;settings.octaves=hostPlay.octaves;settings.octOrder=hostPlay.octOrder;
    settings.stepBeats=hostPlay.stepBeats;settings.gate=hostPlay.gate;settings.swing=hostPlay.swing;settings.velocity=hostPlay.velocity;
    temporaryPlay=false;
  }
  void applyPlay() {if(!keepSettings&&pattern.play.valid)applyPlay(pattern.play);}
  void applyPlay(const Pattern::Play& p) {
    settings.order = p.order; settings.octaves = std::clamp<int>(p.octaves, 1, 4); settings.octOrder = p.octOrder;
    settings.stepBeats = p.stepBeats; settings.gate = p.gate; settings.swing = p.swing; settings.velocity = p.velocity;
  }
  void commitPatternEdit(){
    if(patternEditPending){pattern=slots[curSlot];patternEditPending=false;}
  }
  void commitAfterStep(int off,double t){
    if(!patternEditPending||(collectUntil>=0&&t<collectUntil))return;
    // A new negative nudge/length/direction might move the very next step
    // behind the current one. In that case leave it on the old timeline and
    // try the following boundary instead of emitting a late off-grid note.
    const auto previous=pattern;pattern=slots[curSlot];
    if(sampleOf(stepTime(nextG))<off){pattern=previous;return;}
    patternEditPending=false;
  }
  void switchSlot(int off) {
    endPreviewPlay();
    const auto before=settings;
    if(!patternEditPending&&!previewPlaying)slots[curSlot]=pattern;
    previewWanted=previewPlaying=browserChange=false;
    curSlot = queuedSlot; queuedSlot = -1; slotNow = false;patternEditPending=false;
    pattern = slots[curSlot]; applyPlay();
    if(slotHook.resolve)slotHook.resolve(slotHook.context,off,curSlot,!keepSettings&&pattern.play.valid?&pattern.play:nullptr,before,settings);
    dirty = true;
  }
  void directOn(PhysicalKey &k,int off){if(emit(off,Out::NoteOn,k.pitch,k.vel,k.voiceId,0,k.channel)){k.passed=true;++pass[k.pitch];}}
  void directOff(PhysicalKey &k,int off){
    if(!k.passed)return;
    if(pass[k.pitch])--pass[k.pitch];
    emit(off,Out::NoteOff,k.pitch,0,k.voiceId,pass[k.pitch]?Out::KeepPitch:0,k.channel);k.passed=false;
  }
  void releasePass(int off) {for(int p=0;p<128;++p)for(int i=0;i<keyCount;++i)if(keys[i].pitch==p)directOff(keys[i],off);}
  void mods(int off, float a, float b) {
    if(!modSent || a != lastModA) { if(emit(off, Out::ModA, 0, a)) lastModA = a; }
    if(!modSent || b != lastModB) { if(emit(off, Out::ModB, 0, b)) lastModB = b; }
    modSent = true;
  }
  void doPanic(int off=0) {
    panicRequest = false; releaseAll(off); releasePass(off); mods(off, 0, 0);
    nHeld = 0; if(nPhysical)++physicalRevision; physical.fill(0); keyCount=0;pass.fill(0); nPhysical = 0; sustain = false; run = false; dirty = true;commitPatternEdit();
  }

  // ---- clock
  void clock(const Clock &c) {
    const bool host = c.playing && c.ppqValid && std::isfinite(c.ppq);
    if(host) {
      const double diff = c.ppq - expected;
      const double seek = std::max(1. / 16, pairClock ? settings.stepBeats : L);   // a seek or loop wrap moves by more than a step or goes backwards
      const double back = std::max(64., prevN / 16.) * pps;   // a host clock never runs backwards by more than rounding
      if(!wasHost) { pos = c.ppq; resync(0, true); }
      else if(std::fabs(diff) > seek || diff < -back) { pos = c.ppq; resync(0, false); }
      else pos = c.ppq;                             // drift, rounding or a ramp: re-anchor silently
    } else if(wasHost) { releaseAll(0); }           // transport stopped: release, carry on with the internal clock
    wasHost = host;
  }
  double barStart(double t) const {
    if(barKnown) return barPpq + std::floor((t - barPpq) / beatsPerBar + 1e-9) * beatsPerBar;
    return std::floor(t / beatsPerBar + 1e-9) * beatsPerBar;
  }
  // Start the pattern at song time t: KEY anchors at t; BAR/SONG anchor on the grid, and a start a
  // little after a grid line (up to 1/8 step) still gets that step at t.
  void startAt(double t) {
    // Starting a new grid discards any outstanding rolled-chord replay,
    // including one accepted by a zero-frame control flush.
    replayCollectedStep = false;
    override = -1;
    if(settings.restart == Restart::Key) { anchor = t; nextG = 0; return; }
    anchor = settings.restart == Restart::Bar ? barStart(t) : 0;
    int64_t g = int64_t(std::floor((t - anchor) / L + 1e-9));
    if(g >= 0 && t - nominal(g) >= -tol() && t - nominal(g) < L / 8) { nextG = g; if(t - nominal(g) > tol()) override = t; return; }
    g = std::max<int64_t>(0, g - 1);
    while(nominal(g) < t - tol()) ++g;
    nextG = g;
  }
  double desiredStep() const {
    return std::clamp(modulatedRate(settings.stepBeats, settings.matrixRateOffset), 1. / 64, 4.);
  }
  double desiredSwing() const {
    return std::clamp(settings.swing + .25 * settings.matrixSwingOffset, .5, .75);
  }
  bool differsFromBase(double rate, double swing) const {
    return rate != std::clamp(settings.stepBeats, 1. / 64, 4.) || swing != std::clamp(settings.swing, .5, .75);
  }
  void startGrid() {
    const bool wasModulated = pairClock;
    const double rate = desiredStep();
    committedSwing = desiredSwing();
    pairClock = settings.timingRequested() && differsFromBase(rate, committedSwing);
    if(pairClock || wasModulated) L = rate;
  }
  void updateGridRequest() {
    // A request present only between downbeats has never entered the clock.
    // Ordinary host rate/swing edits keep their established semantics until a latch.
    if(!pairClock) {
      committedSwing = std::clamp(settings.swing, .5, .75);
      if(settings.stepBeats != L) retime();
    }
  }
  void commitPair(int64_t g, double t, int off) {
    if(!pairClock && !settings.timingRequested()) return;
    const double rate = desiredStep(), swing = desiredSwing();
    if(rate != L || swing != committedSwing) {
      // t is the incoming even trigger already promised to the preceding slide.
      // Crossed nudges and clipped starts use the actual admission time. Ordinary
      // triggers keep their exact PPQ so rounding never accumulates between pairs.
      const double onset = sampleOf(t) < off ? timeOf(off) : t;
      const double nudge = std::clamp<int>(at(Trig, g).nudge, -23, 23) / 48.;
      L = rate;
      committedSwing = swing;
      anchor = onset - nudge * (2. * L * swing) - g * L;
    }
    // After returning to the base, subsequent explicit host changes again use
    // the historical restart/grid rules. The existing phase carries forward.
    pairClock = differsFromBase(rate, swing);
  }
  void resync(int off, bool transportStart) {
    releaseAll(off);
    if(!run) return;
    startGrid();
    startAt(timeOf(off));
    if(settings.restart == Restart::Key) { gBegin = 0; notePos = 0; }
    else { if(transportStart || gBegin > nextG) gBegin = nextG; notePos = settings.restAdvance ? nextG - gBegin : countOn(gBegin, nextG); }
    walk = 0; prevCond = true;
  }
  void retime() {
    const double old = L; L = std::clamp(settings.stepBeats, 1. / 64, 4.);
    if(!run || old <= 0) return;
    if(settings.restart == Restart::Key) { const double t = anchor + nextG * old; anchor = t - nextG * L; }
    else { const int64_t keep = nextG; startAt(timeOf(0)); gBegin += nextG - keep; }
  }
  int64_t countOn(int64_t from, int64_t to) const {   // trig-on steps in [from, to)
    if(to <= from) return 0;
    const int len = pattern.len(Trig);
    if(pattern.laneDir[Trig] == Dir::Fwd || pattern.laneDir[Trig] == Dir::Rev) {
      int per = 0; for(int i = 0; i < len; ++i) per += pattern.steps[i].on;
      int64_t full = (to - from) / len, c = full * per;
      for(int64_t g = from + full * len; g < to; ++g) c += at(Trig, g).on;
      return c;
    }
    int64_t c = 0; for(int64_t g = from; g < to && g - from < 1000000; ++g) c += at(Trig, g).on;
    return c;
  }

  // ---- state and settings changes
  void stateChange() {
    const State s = settings.state;
    if(s == prevState) return;
    if(prevState == State::Off) {          // the arp takes over: end pass-through notes, start if keys are down
      releasePass(0);
      rebuildHeldFromPhysical(); if(nHeld) begin(0);
    } else if(s == State::Off) {           // back to plain playing: release the arp, sound the keys still down
      releaseAll(0); mods(0, 0, 0); run = false;commitPatternEdit();
      rebuildHeldFromPhysical();
      emit(0, Out::ToDirect, 0, 0); // generated offs precede this; direct notes follow
      for(int p=0;p<128;++p)for(int i=0;i<keyCount;++i)if(keys[i].pitch==p)directOn(keys[i],0);
    } else if(prevState == State::Latch && s == State::On) {   // latched notes that are no longer down go away
      rebuildHeldFromPhysical(); if(!nHeld) stop();
    }
    prevState = s;
  }
  void rebuildHeldFromPhysical() {
    nHeld = 0; dirty = true;
    std::array<uint8_t, 128> idx{}; int k = 0;
    for(int p = 0; p < 128; ++p) if(physical[p]) idx[k++] = uint8_t(p);
    std::sort(idx.begin(), idx.begin() + k, [&](uint8_t a, uint8_t b) { return physOrder[a] < physOrder[b]; });
    for(int i = 0; i < k && nHeld < MaxHeld; ++i) held[nHeld++] = {idx[i], physVel[idx[i]], physOrder[idx[i]]};
  }
  void checkSettings() {
    if(settings.order != sOrder || settings.octaves != sOct || settings.octOrder != sOctOrder || settings.seed != sSeed) {
      sOrder = settings.order; sOct = settings.octaves; sOctOrder = settings.octOrder; sSeed = settings.seed; dirty = true;
    }
    if(settings.chord != sChord || settings.chordMode != sChordMode || settings.chordShape != sChordShape || settings.chordVoice != sChordVoice ||
       settings.chordInv != sChordInv || (settings.chord >= 0 && (settings.scale != sScale || settings.scaleRoot != sScaleRoot))) {
      sChord = settings.chord; sChordMode = settings.chordMode; sChordShape = settings.chordShape; sChordVoice = settings.chordVoice;
      sChordInv = settings.chordInv; sScale = settings.scale; sScaleRoot = settings.scaleRoot; dirty = true;
    }
  }

  // ---- keys
  void addHeld(uint8_t p, float v, uint32_t ord) {
    for(int i = 0; i < nHeld; ++i) if(held[i].pitch == p) { held[i].vel = v; dirty = true; return; }
    if(nHeld < MaxHeld) { held[nHeld++] = {p, v, ord}; dirty = true; }
  }
  void removeHeld(uint8_t p) {
    for(int i = 0; i < nHeld; ++i) if(held[i].pitch == p) {
      for(int j = i + 1; j < nHeld; ++j) held[j - 1] = held[j];
      --nHeld; dirty = true; break;
    }
    // a key beyond the 16 held ones takes the free place
    if(nHeld < MaxHeld) for(int q = 0; q < 128 && nHeld < MaxHeld; ++q)
      if(physical[q]) { bool in = false; for(int i = 0; i < nHeld; ++i) in |= held[i].pitch == q; if(!in) addHeld(uint8_t(q), physVel[q], physOrder[q]); }
  }
  // Match the original VST identity (pitch/channel/id); use a positive internal
  // voice ID for unavailable or simultaneously colliding IDs. This avoids the
  // synth's -1 wildcard from releasing another channel's same-pitch voice.
  int32_t voiceId(const Input &k){
    auto used=[&](int32_t id){for(int i=0;i<keyCount;++i)if(keys[i].pitch==k.pitch&&keys[i].voiceId==id)return true;return false;};
    if(k.noteId>=0&&!used(k.noteId))return k.noteId;
    for(;;){
      const int32_t candidate=nextVoiceId;nextVoiceId=nextVoiceId>0?nextVoiceId-1:std::numeric_limits<int32_t>::max();
      if(!used(candidate))return candidate;
    }
  }
  void input(const Input &k, int off) {
    if(k.kind == Input::Sustain) { sustainPedal(k.down, off); return; }
    if(k.kind==Input::Panic){doPanic(off);if(panicSlotReserved){++ocap;panicSlotReserved=false;}emit(off,Out::Panic,0,0);return;}
    if(!validNoteInput(k))return; // no malformed note can alter the held-key ledger
    const bool firstPhysical=nPhysical==0;
    if(k.down){
      // An explicit duplicate ID is a retrigger, not an extra unmatched voice.
      // Anonymous MIDI note-ons are distinct and pair FIFO with later offs.
      if(k.noteId>=0)for(int i=0;i<keyCount;++i)if(keys[i].pitch==k.pitch&&keys[i].channel==k.channel&&keys[i].hostId==k.noteId){
        if(settings.state==State::Off)directOff(keys[i],off);
        for(int j=i+1;j<keyCount;++j)keys[j-1]=keys[j];
        --keyCount;break;
      }
      if(keyCount==MaxPhysicalKeys){++droppedEvents;return;} // never pass an untrackable note
      auto &key=keys[keyCount];key={k.pitch,k.channel,k.noteId,voiceId(k),k.velocity,serial++,false};++keyCount;
      if(!physical[k.pitch]){++nPhysical;++physicalRevision;}
      physical[k.pitch]=1;physVel[k.pitch]=k.velocity;physOrder[k.pitch]=key.order;
      if(settings.state==State::Off)directOn(key,off);
    }else{
      int matched=-1;
      for(int i=0;i<keyCount;++i){const auto&key=keys[i];if(key.pitch!=k.pitch||key.channel!=k.channel)continue;
        if(k.noteId>=0){if(key.hostId==k.noteId){matched=i;break;}}
        else if(matched<0||key.hostId<0){matched=i;if(key.hostId<0)break;} // oldest anonymous, or oldest known ID if the host omitted the release ID
      }
      if(matched<0)return; // stale/mismatched release cannot kill another channel or identity
      if(settings.state==State::Off)directOff(keys[matched],off);
      for(int j=matched+1;j<keyCount;++j)keys[j-1]=keys[j];
      --keyCount;
      bool remains=false;
      for(int i=keyCount-1;i>=0;--i)if(keys[i].pitch==k.pitch){physVel[k.pitch]=keys[i].vel;physOrder[k.pitch]=keys[i].order;remains=true;break;}
      if(!remains&&physical[k.pitch]){physical[k.pitch]=0;--nPhysical;++physicalRevision;}
    }
    if(settings.state==State::Off){
      if(physical[k.pitch])addHeld(k.pitch,physVel[k.pitch],physOrder[k.pitch]);else removeHeld(k.pitch);
      return;
    }
    const bool latch = settings.state == State::Latch;
    const bool wasRunning = nHeld > 0;
    if(k.down) {
      const bool fresh = latch && firstPhysical && nHeld;   // first key after all were up replaces the latched chord
      if(fresh) { nHeld = 0; dirty = true; }
      addHeld(k.pitch, k.velocity, physOrder[k.pitch]);
      if(!wasRunning || fresh) { if(fresh) releaseAll(off); begin(off); }
      else collect(off);
    } else if(!latch && !sustain) {
      if(physical[k.pitch])addHeld(k.pitch,physVel[k.pitch],physOrder[k.pitch]);else removeHeld(k.pitch);
      if(nHeld == 0) stop();
    }
  }
  // keys released: the arp stops; a tied note still ends where its tie says
  void stop() {
    if(tieCarry) for(int i = 0; i < nTied; ++i) schedule(nominal(nextG + 1) - 1e-9, tied[i], false, 0);
    nTied = 0; tieCarry = false; run = false;commitPatternEdit();
  }
  void sustainPedal(bool down, int off) {
    sustain = down;
    if(!down && settings.state == State::On) { rebuildHeldFromPhysical(); if(!nHeld) stop(); }
    (void)off;
  }
  void begin(int off) {
    commitPatternEdit();run = true; walk = 0; prevCond = true; notePos = 0; nTied = 0; tieCarry = false; dirty = true; lastPitch = -1;
    const double t = timeOf(off);
    startGrid();
    startAt(t);
    gBegin = nextG;
    collectUntil = -2;   // armed: the first step that plays opens the window
  }
  // A key that arrives shortly after the first step (a rolled chord) restarts that step with the full chord.
  void collect(int off) {
    const double t = timeOf(off);
    if(collectUntil < 0 || t > collectUntil) return;
    const double until = collectUntil;
    releaseAll(off);                  // ends the partial first step (only it can sound this early)
    collectUntil = until; nextG = collectG; override = t; notePos = collectPos; dirty = true;
    replayCollectedStep = true;
  }

  // ---- note list for the held chord
  // The note pool: the held keys, or with chord mode every held key's chord (duplicates merged, loudest kept).
  int pool(std::array<Held, MaxPool> &h) const {
    if(settings.chord < 0) { for(int i = 0; i < nHeld; ++i) h[i] = held[i]; return nHeld; }
    int n = 0;
    for(int i = 0; i < nHeld; ++i) {
      const int key = held[i].pitch; chords::Def d{};
      if(settings.chordMode == chords::Mode::Scale) {
        const bool lock = settings.scale != Scale::Off;
        d = chords::fromScale(key, settings.scaleRoot, ScaleMask[int(lock ? settings.scale : Scale::Major)], chords::Shapes[std::clamp(settings.chordShape, 0, chords::ShapeCount - 1)]);
      } else if(settings.chord < chords::Count) d = chords::Table[settings.chord];
      else d = user[std::clamp(settings.chord - chords::Count, 0, UserChords - 1)];
      if(d.n < 1) { d.n = 1; d.iv[0] = 0; }   // empty user slot: the key itself
      int8_t notes[chords::MaxNotes]; const int k = chords::build(key, d, settings.chordVoice, settings.chordInv, notes);
      for(int j = 0; j < k; ++j) {
        bool dup = false;
        for(int q = 0; q < n; ++q) if(h[q].pitch == uint8_t(notes[j])) { h[q].vel = std::max(h[q].vel, held[i].vel); dup = true; }
        if(!dup && n < MaxPool) h[n++] = {uint8_t(notes[j]), held[i].vel, held[i].order};
      }
    }
    return n;
  }
  void build() {
    dirty = false;
    std::array<Held, MaxPool> h{}; const int nPool = pool(h);
    nSorted = nPool;
    std::sort(h.begin(), h.begin() + nPool, [](const Held &a, const Held &b) { return a.pitch < b.pitch; });
    for(int i = 0; i < nPool; ++i) { sorted[i] = h[i].pitch; sortedVel[i] = h[i].vel; }
    const int oct = std::clamp(settings.octaves, 1, 4);
    const bool range = settings.octOrder == OctOrder::Up && settings.order != Order::Played && settings.order != Order::Chord && settings.order != Order::Seq;
    // base list B: the chord, or the chord spread over the octave range
    std::array<uint8_t, MaxPool * 4> B{}; std::array<float, MaxPool * 4> BV{}; int m = 0;
    if(range) { for(int k = 0; k < oct; ++k) for(int i = 0; i < nPool; ++i) { B[m] = uint8_t(std::min(127, sorted[i] + 12 * k)); BV[m++] = sortedVel[i]; } }
    else { for(int i = 0; i < nPool; ++i) { B[m] = sorted[i]; BV[m++] = sortedVel[i]; } }
    std::array<uint8_t, MaxSeq> P{}; int np = 0;
    auto put = [&](int i) { if(np < MaxSeq) P[np++] = uint8_t(i); };
    switch(settings.order) {
      case Order::Down: for(int i = m - 1; i >= 0; --i) put(i); break;
      case Order::UpDown: for(int i = 0; i < m; ++i) put(i); for(int i = m - 2; i > 0; --i) put(i); break;
      case Order::UpDownIncl: for(int i = 0; i < m; ++i) put(i); for(int i = m - 1; i >= 0; --i) put(i); break;
      case Order::DownUp: for(int i = m - 1; i >= 0; --i) put(i); for(int i = 1; i < m - 1; ++i) put(i); break;
      case Order::Played: {
        std::array<Held, MaxPool> q = h;   // played order; a key's chord notes keep its order, low to high
        stableSort(q.begin(), q.begin() + nPool, [](const Held &a, const Held &b) { return a.order < b.order; });
        for(int i = 0; i < nPool; ++i) for(int j = 0; j < m; ++j) if(B[j] == q[i].pitch) put(j);
        break;
      }
      case Order::Converge: for(int i = 0; i < m; ++i) put(i & 1 ? m - 1 - i / 2 : i / 2); break;
      case Order::Diverge: for(int i = m - 1; i >= 0; --i) put(i & 1 ? m - 1 - i / 2 : i / 2); break;
      case Order::Thumb: if(m == 1) put(0); for(int i = 1; i < m; ++i) { put(0); put(i); } break;
      case Order::Pinky: if(m == 1) put(0); for(int i = 0; i < m - 1; ++i) { put(m - 1); put(i); } break;
      default: for(int i = 0; i < m; ++i) put(i); break;
    }
    std::array<int8_t, 8> O{}; int no = 0;
    if(range) O[no++] = 0;
    else switch(settings.octOrder) {
      case OctOrder::Down: for(int k = oct - 1; k >= 0; --k) O[no++] = int8_t(k); break;
      case OctOrder::UpDown: for(int k = 0; k < oct; ++k) O[no++] = int8_t(k); for(int k = oct - 2; k > 0; --k) O[no++] = int8_t(k); break;
      default: for(int k = 0; k < oct; ++k) O[no++] = int8_t(k); break;
    }
    nSeq = 0;
    auto add = [&](int i, int k) { if(nSeq < MaxSeq) { seq[nSeq] = uint8_t(std::clamp(B[i] + 12 * k, 0, 127)); seqVel[nSeq++] = BV[i]; } };
    if(settings.octOrder == OctOrder::Alternate && !range) { for(int i = 0; i < np; ++i) for(int k = 0; k < no; ++k) add(P[i], O[k]); }
    else for(int k = 0; k < no; ++k) for(int i = 0; i < np; ++i) add(P[i], O[k]);
    if(settings.order == Order::RandomOnce)   // seeded shuffle, the same for the same chord
      for(int i = nSeq - 1; i > 0; --i) { int j = int(hash(settings.seed, i, 7u + nSeq) % uint32_t(i + 1)); std::swap(seq[i], seq[j]); std::swap(seqVel[i], seqVel[j]); }
    passes = no;
    // a chord change while running continues after the last played note instead of jumping
    if(run && lastPitch >= 0 && nSeq && settings.order != Order::Random && settings.order != Order::Walk && settings.order != Order::Chord && settings.order != Order::Seq) {
      int next = -1;
      for(int i = 0; i < nSeq; ++i) if(seq[i] == lastPitch) { next = i + 1; break; }
      if(next < 0) for(int i = 0; i < nSeq; ++i) if(seq[i] > lastPitch) { next = i; break; }
      if(next < 0) next = 0;
      notePos = next;
    }
  }

  int laneIndex(int lane, int64_t g) const {
    const int len = pattern.len(lane);
    auto phase=[&](int period){const int q=int(g%period);return q<0?q+period:q;};
    switch(pattern.laneDir[lane]) {
      case Dir::Rev: return len - 1 - phase(len);
      case Dir::Pendulum: { if(len == 1) return 0; const int per = 2 * len - 2, q = phase(per); return q < len ? q : per - q; }
      case Dir::Random: return int(hash(settings.seed, g, 100u + lane) % uint32_t(len));
      default: return phase(len);
    }
  }
  const Step &at(int lane, int64_t g) const { return pattern.steps[laneIndex(lane, g)]; }

  // Conditions count loops of the pattern (TRIG lane) since the pattern started, like Elektron.
  bool condition(const Step &s, int64_t g) const {
    const int64_t loop = (g - (settings.restart == Restart::Key ? 0 : gBegin - gBegin % pattern.len(Trig))) / pattern.len(Trig);
    float hard = 0; for(int i = 0; i < nHeld; ++i) hard = std::max(hard, held[i].vel);
    switch(s.cond) {
      case Cond::Ratio: { int b = std::clamp<int>(s.b, 1, 8), a = std::clamp<int>(s.a, 1, b); return loop % b == a - 1; }
      case Cond::First: return loop == 0;
      case Cond::NotFirst: return loop != 0;
      case Cond::Pre: return prevCond;
      case Cond::NotPre: return !prevCond;
      case Cond::Fill: return settings.fill;
      case Cond::NotFill: return !settings.fill;
      case Cond::Held: return nHeld >= s.a;
      case Cond::Hard: return hard * 127 + .5 >= settings.hardVelocity;
      default: return true;
    }
  }

  void segment(int s0, int s1) {
    for(int guard = 0; guard < 100000; ++guard) {
      int best = -1;
      for(int i = 0; i < nPend; ++i)
        if(best < 0 || pend[i].t < pend[best].t - 1e-12 || (std::fabs(pend[i].t - pend[best].t) <= 1e-12 && !pend[i].on && pend[best].on)) best = i;
      const double bt = best >= 0 ? pend[best].t : std::numeric_limits<double>::infinity();
      const double ts = run ? stepTime(nextG) : std::numeric_limits<double>::infinity();
      const bool stepFirst = ts < bt - 1e-12 || (std::fabs(ts - bt) <= 1e-12 && best >= 0 && pend[best].on);
      const double t = stepFirst ? ts : bt;
      if(!std::isfinite(t)) return;
      const int off = std::max({sampleOf(t), s0, cursor});   // never behind what was already emitted (crossed nudges)
      if(off >= s1) return;
      cursor = off;
      if(stepFirst) { const int64_t g = nextG++; fire(g, t, off); override = -1;commitAfterStep(off,t); }
      else { Pending p = pend[best]; pend[best] = pend[--nPend]; play(p, off); }
    }
  }
  void play(const Pending &p, int off) {
    if(p.on) {
      if(sound[p.pitch] && (p.flags & Out::Glide)) {   // slide into the same pitch: it just keeps sounding
        int k = -1; for(int i = 0; i < nPend; ++i) if(!pend[i].on && pend[i].pitch == p.pitch && (k < 0 || pend[i].t < pend[k].t)) k = i;
        if(k >= 0) pend[k] = pend[--nPend];
        return;
      }
      if(sound[p.pitch]) {   // same pitch still sounding: end it now and drop its pending off
        noteOff(off, p.pitch);
        int k = -1; for(int i = 0; i < nPend; ++i) if(!pend[i].on && pend[i].pitch == p.pitch && (k < 0 || pend[i].t < pend[k].t)) k = i;
        if(k >= 0) pend[k] = pend[--nPend];
      }
      if(emit(off, Out::NoteOn, p.pitch, p.vel, -1, p.flags)) { ++sound[p.pitch]; ++soundTotal; }
    } else noteOff(off, p.pitch);
  }
  bool schedule(double t, uint8_t pitch, bool on, float vel, uint8_t flags = 0) { if(nPend >= MaxPending) return false; pend[nPend++] = {t, pitch, on, vel, flags}; return true; }
  // ---- scale lock
  bool inScale(int p) const { const int r = ((p - settings.scaleRoot) % 12 + 12) % 12; return ScaleMask[int(settings.scale)] >> r & 1; }
  int snap(int p) const {   // nearest scale tone, the lower one on a tie
    if(settings.scale == Scale::Off) return p;
    for(int d = 0; d < 12; ++d) { if(inScale(p - d)) return p - d; if(inScale(p + d)) return p + d; }
    return p;
  }
  int degree(int p, int n) const {   // move n scale degrees from p (snapped first)
    p = snap(p);
    for(; n > 0; --n) { ++p; while(!inScale(p)) ++p; }
    for(; n < 0; ++n) { --p; while(!inScale(p)) --p; }
    return p;
  }
  int pitchOf(int base, int semis) const {
    if(settings.scale == Scale::Off) return base + semis + settings.transpose;
    const int p = settings.degrees ? degree(base, semis) : base + semis;
    return snap(p + settings.transpose);
  }

  static int fold(int p) { while(p > MaxPitch) p -= 12; while(p < MinPitch) p += 12; return p; }

  void fire(int64_t g, double t, int off) {
    bool replay = replayCollectedStep;
    replayCollectedStep = false;
    if(queuedSlot >= 0 && (g - gBegin) % pattern.len(Trig) == 0) {
      const double oldSwing=settings.swing;
      switchSlot(off);
      // The slot hook has resolved authored base values and the matrix overlay.
      // A live timing overlay preserves the accepted boundary in every restart mode.
      if(!pairClock && !(g & 1) && !replay && settings.timingRequested() && differsFromBase(desiredStep(), desiredSwing())) {
        committedSwing = std::clamp(oldSwing, .5, .75);
        pairClock = true;
      }
      if(!pairClock && settings.stepBeats != L && settings.restart == Restart::Key) {   // the new rate starts with this step
        const double tg = anchor + g * L; L = std::clamp(settings.stepBeats, 1. / 64, 4.); anchor = tg - g * L;
      } else if(!pairClock&&settings.restart!=Restart::Key&&(settings.stepBeats!=L||settings.swing!=oldSwing)){
        // BAR/SONG stay on the new global grid. Re-anchor here, not at the next
        // process() call: otherwise its retime sees the just-fired step again.
        const int64_t oldG=g;
        L=std::clamp(settings.stepBeats,1./64,4.);
        const double boundary=timeOf(off);
        anchor=settings.restart==Restart::Bar?barStart(boundary):0.;override=-1;
        int64_t first=std::max<int64_t>(0,int64_t(std::floor((boundary-anchor)/L))-1);
        while(sampleOf(stepTime(first))<off)++first;
        gBegin+=first-oldG;
        if(sampleOf(stepTime(first))>off){nextG=first;return;} // no new-grid event at the old loop boundary
        g=first;t=stepTime(g);nextG=g+1;replay=false; // coincident new-grid step is consumed once
      }
    }
    if(!pairClock) committedSwing = std::clamp(settings.swing, .5, .75);
    if(!(g & 1) && !replay) commitPair(g, t, off); // rests, ties and failed probability also count
    mods(off, at(ModA, g).modA / 100.f, at(ModB, g).modB / 100.f);   // mod lanes run every step, like an LFO
    const Step &trig = at(Trig, g);
    const uint8_t glide = slideCarry ? uint8_t(Out::Glide) : uint8_t(0); slideCarry = false;
    lastTrig = laneIndex(Trig, g);
    const double d = nominal(g + 1) - nominal(g);
    if(tieCarry) {   // the previous step's tied note is still sounding: it covers this step
      if(trig.on && trig.tie) return;                        // the tie continues
      for(int i = 0; i < nTied; ++i) schedule(nominal(g + 1) - 1e-9, tied[i], false, 0);
      nTied = 0; tieCarry = false; return;
    }
    if(!trig.on) { if(settings.restAdvance) ++notePos; return; }
    if(dirty) build();
    if(nSeq == 0) return;
    if(collectUntil == -2) { collectG = g; collectPos = notePos; collectUntil = t + settings.collectMs * 1e-3 * bpmNow / 60; }
    else if(collectUntil >= 0 && g != collectG) collectUntil = -1;
    const Step &cs = at(CondLane, g);
    const double p = std::clamp(at(Prob, g).prob / 100. * settings.chance, 0., 1.);
    bool ok = condition(cs, g);
    if(ok && p < 1) ok = unit(hash(settings.seed, g, 1)) < p;
    // PRE/!PRE read the stored result but never change it (Elektron)
    if(cs.cond != Cond::Pre && cs.cond != Cond::NotPre && (cs.cond != Cond::Always || p < 1)) prevCond = ok;
    const int64_t np = notePos++;   // rests do not consume notes; failed conditions do (keeps the phrase shape)
    if(!ok) return;
    std::array<uint8_t, MaxPool> notes{}; std::array<float, MaxPool> nv{}; int nn = 0;
    const int semis = at(Note, g).note;
    auto push = [&](int pitch, float v) { pitch = fold(pitch); bool dup = false; for(int i = 0; i < nn; ++i) dup |= notes[i] == pitch; if(!dup && nn < MaxPool) { notes[nn] = uint8_t(pitch); nv[nn++] = v; } };
    switch(settings.order) {
      case Order::Chord: { const int k = int(np % std::max(1, passes)); for(int i = 0; i < nSorted; ++i) push(pitchOf(sorted[i] + 12 * octaveAt(k), semis), sortedVel[i]); break; }
      case Order::Seq: { const int ns = nSorted; int idx = semis, w = ((idx % ns) + ns) % ns, oct = (idx - w) / ns; push(pitchOf(sorted[w] + 12 * std::clamp(oct, -2, 4), 0), sortedVel[w]); break; }
      case Order::Random: { const int i = int(hash(settings.seed, g, 2) % uint32_t(nSeq)); push(pitchOf(seq[i], semis), seqVel[i]); break; }
      case Order::Walk: {
        if(np > 0) walk += (hash(settings.seed, g, 3) & 1) ? 1 : -1;
        const int64_t per = std::max<int64_t>(1, 2 * nSeq - 2); walk = ((walk % per) + per) % per;
        const int idx = nSeq == 1 ? 0 : int(walk < nSeq ? walk : per - walk);
        push(pitchOf(seq[idx], semis), seqVel[idx]); break;
      }
      default: { const int i = int(np % nSeq); push(pitchOf(seq[i], semis), seqVel[i]); break; }
    }
    if(nn == 0) return;
    lastPitch = settings.order == Order::Chord || settings.order == Order::Seq ? -1 : int(seq[np % nSeq]);
    const float sv = at(Vel, g).vel / 127.f;
    const Step &rs = at(Ratch, g);
    const int r = std::clamp<int>(rs.ratch, 1, 8);
    const double gf = std::clamp(at(Gate, g).gate / 100. * settings.gate, .01, 2.);
    const double base = nominal(g) + nudgeOf(g), sub = d / r;
    const double now = std::max(t, timeOf(off));   // a step that fires late (negative nudge at a start) starts now
    const bool slide = trig.slide && !trig.tie;
    const double slideEnd = stepTime(g + 1) + 2 * pps;   // past the next step's start, so the next note is legato
    const float acc = trig.accent ? float(std::clamp(settings.accent, 0., 1.)) : 0.f;
    const uint8_t flags = uint8_t((trig.accent ? Out::Accent : 0) | glide);
    // every note needs room for its on and off events
    if(nPend + 2 * nn * r > MaxPending) { ++droppedEvents; return; }
    for(int j = 0; j < r; ++j) {
      if(j > 0 && rs.ratchProb < 100 && unit(hash(settings.seed, g, 40u + j)) * 100 >= rs.ratchProb) continue;
      const double on = j == 0 ? now : std::max(base + j * sub, now);
      const double end = slide && j == r - 1 ? std::max(slideEnd, base + j * sub + gf * sub) : base + j * sub + gf * sub;
      const float ramp = r > 1 ? 1 + std::clamp<int>(rs.ratchVel, -100, 100) / 100.f * j / (r - 1) : 1.f;
      const int climb = std::clamp<int>(rs.ratchPitch, -12, 12) * j;
      std::array<uint8_t, MaxPool> hp{}; int nh = 0;   // this hit's pitches: the climb can fold two notes together
      for(int i = 0; i < nn; ++i) {
        const uint8_t pitch = uint8_t(climb ? fold(snap(notes[i] + climb)) : notes[i]);
        bool dup = false; for(int q = 0; q < nh; ++q) dup |= hp[q] == pitch;
        if(dup) continue;
        hp[nh++] = pitch;
        const float played = nv[i];
        float vel = settings.velocity == VelSource::Pattern ? sv : settings.velocity == VelSource::Played ? played : sv * played;
        vel = std::clamp((vel + acc * (1 - vel)) * ramp, 1 / 127.f, 1.f);
        const uint8_t f = j == 0 ? flags : uint8_t(flags & Out::Accent);
        if(j == 0) play({on, pitch, true, vel, f}, off); else schedule(on, pitch, true, vel, f);
        if(trig.tie && j == r - 1) { if(nTied < MaxPool) tied[nTied++] = pitch; }
        else schedule(std::max(end, on + 2 * pps) - 1e-9, pitch, false, 0);
      }
    }
    if(trig.tie) tieCarry = nTied > 0;
    slideCarry = slide;
  }
  int octaveAt(int k) const {
    const int oct = std::clamp(settings.octaves, 1, 4);
    switch(settings.octOrder) {
      case OctOrder::Down: return oct - 1 - k % oct;
      case OctOrder::UpDown: { if(oct == 1) return 0; const int per = 2 * oct - 2, q = k % per; return q < oct ? q : per - q; }
      default: return k % oct;
    }
  }
};

}  // namespace xs::arp
