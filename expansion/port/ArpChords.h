// Xsynth 2000 ARP chord memory: one held key -> a chord. Header-only, no allocation, realtime safe.
// Names are chord symbols only (what the chord is), per the naming rule.
#pragma once
#include <algorithm>
#include <cstdint>
namespace xs::arp::chords {

constexpr int MaxNotes = 7, UserSlots = 8;   // UserSlots: LEARN slots (USER 1..8)
enum class Group : uint8_t { Power, Triad, Sixth, Seventh, Extended, Sus, Add, Stack, Cluster, Spread, Count };
inline constexpr const char *GroupNames[] = {"POWER", "TRIAD", "SIXTH", "SEVENTH", "9 / 11 / 13", "SUS", "ADD", "4THS / 5THS", "CLUSTER", "WIDE"};
struct Def { const char *name; Group group; int8_t n; int8_t iv[MaxNotes]; };

// Intervals in semitones from the held key, lowest first. WIDE = fixed open voicings (voicing/inversion still apply).
inline constexpr Def Table[] = {
  {"5", Group::Power, 2, {0, 7}},                 {"5+8", Group::Power, 3, {0, 7, 12}},
  {"8", Group::Power, 2, {0, 12}},                {"5+8+5", Group::Power, 4, {0, 7, 12, 19}},
  {"4", Group::Power, 2, {0, 5}},
  {"maj", Group::Triad, 3, {0, 4, 7}},            {"m", Group::Triad, 3, {0, 3, 7}},
  {"dim", Group::Triad, 3, {0, 3, 6}},            {"aug", Group::Triad, 3, {0, 4, 8}},
  {"6", Group::Sixth, 4, {0, 4, 7, 9}},           {"m6", Group::Sixth, 4, {0, 3, 7, 9}},
  {"6/9", Group::Sixth, 5, {0, 4, 7, 9, 14}},     {"m6/9", Group::Sixth, 5, {0, 3, 7, 9, 14}},
  {"maj7", Group::Seventh, 4, {0, 4, 7, 11}},     {"m7", Group::Seventh, 4, {0, 3, 7, 10}},
  {"7", Group::Seventh, 4, {0, 4, 7, 10}},        {"m7b5", Group::Seventh, 4, {0, 3, 6, 10}},
  {"dim7", Group::Seventh, 4, {0, 3, 6, 9}},      {"m(maj7)", Group::Seventh, 4, {0, 3, 7, 11}},
  {"maj7#5", Group::Seventh, 4, {0, 4, 8, 11}},
  {"maj9", Group::Extended, 5, {0, 4, 7, 11, 14}},  {"m9", Group::Extended, 5, {0, 3, 7, 10, 14}},
  {"9", Group::Extended, 5, {0, 4, 7, 10, 14}},     {"m11", Group::Extended, 6, {0, 3, 7, 10, 14, 17}},
  {"m11 no9", Group::Extended, 5, {0, 3, 7, 10, 17}}, {"maj7#11", Group::Extended, 5, {0, 4, 7, 11, 18}},
  {"maj9#11", Group::Extended, 6, {0, 4, 7, 11, 14, 18}}, {"m9 no5", Group::Extended, 4, {0, 3, 10, 14}},
  {"13", Group::Extended, 5, {0, 4, 10, 14, 21}},   {"m13", Group::Extended, 5, {0, 3, 10, 14, 21}},
  {"7b9", Group::Extended, 5, {0, 4, 7, 10, 13}},   {"7#9", Group::Extended, 5, {0, 4, 7, 10, 15}},
  {"m7b9", Group::Extended, 5, {0, 3, 7, 10, 13}},
  {"sus2", Group::Sus, 3, {0, 2, 7}},             {"sus4", Group::Sus, 3, {0, 5, 7}},
  {"7sus4", Group::Sus, 4, {0, 5, 7, 10}},        {"9sus4", Group::Sus, 5, {0, 5, 7, 10, 14}},
  {"7sus2", Group::Sus, 4, {0, 2, 7, 10}},        {"sus2sus4", Group::Sus, 4, {0, 2, 5, 7}},
  {"add9", Group::Add, 4, {0, 4, 7, 14}},         {"m(add9)", Group::Add, 4, {0, 3, 7, 14}},
  {"add11", Group::Add, 4, {0, 4, 7, 17}},        {"m(add11)", Group::Add, 4, {0, 3, 7, 17}},
  {"maj(add2)", Group::Add, 4, {0, 2, 4, 7}},     {"m(add2)", Group::Add, 4, {0, 2, 3, 7}},
  {"4ths x3", Group::Stack, 3, {0, 5, 10}},       {"4ths x4", Group::Stack, 4, {0, 5, 10, 15}},
  {"4ths x5", Group::Stack, 5, {0, 5, 10, 15, 20}}, {"4ths+M3", Group::Stack, 5, {0, 5, 10, 15, 19}},
  {"#4+4", Group::Stack, 3, {0, 6, 11}},          {"5ths x3", Group::Stack, 3, {0, 7, 14}},
  {"5ths x4", Group::Stack, 4, {0, 7, 14, 21}},   {"5ths x5", Group::Stack, 5, {0, 7, 14, 21, 28}},
  {"b2 cluster", Group::Cluster, 3, {0, 1, 2}},   {"M2 cluster", Group::Cluster, 3, {0, 2, 4}},
  {"m cluster", Group::Cluster, 4, {0, 2, 3, 5}}, {"b2+5", Group::Cluster, 3, {0, 1, 7}},
  {"#4+5", Group::Cluster, 3, {0, 6, 7}},         {"4 cluster", Group::Cluster, 4, {0, 2, 4, 5}},
  {"m9 1-5-b7-9-b3", Group::Spread, 5, {0, 7, 10, 14, 15}},
  {"m11 1-b7-b3-11", Group::Spread, 4, {0, 10, 15, 17}},
  {"m11 1-5-b7-b3-11", Group::Spread, 5, {0, 7, 10, 15, 17}},
  {"m9 1-b7-9-b3-5", Group::Spread, 5, {0, 10, 14, 15, 19}},
  {"maj9 1-5-M7-9-M3", Group::Spread, 5, {0, 7, 11, 14, 16}},
  {"7sus4 1-5-b7-4", Group::Spread, 4, {0, 7, 10, 17}},
  {"m7 1-5-b3-b7", Group::Spread, 4, {0, 7, 15, 22}},
  {"maj 1-5-M3", Group::Spread, 3, {0, 7, 16}},
  {"m 1-5-b3", Group::Spread, 3, {0, 7, 15}},
};
constexpr int Count = int(sizeof(Table) / sizeof(Table[0]));

enum class Voicing : uint8_t { Close, Drop2, Drop3, Spread, Open, Count };
inline constexpr const char *VoicingNames[] = {"CLOSE", "DROP 2", "DROP 3", "SPREAD", "BASS -8"};
enum class Mode : uint8_t { Fixed, Scale, Count };   // Fixed: same shape on every key. Scale: shape built from scale degrees.

// Builds the chord for one key. inversion moves the lowest notes up an octave, one per step.
// Output is sorted and deduplicated; notes past 0..127 fold back by octaves. Returns the note count.
inline int build(int key, const Def &d, Voicing v, int inversion, int8_t out[MaxNotes]) {
  int x[MaxNotes] = {}; const int n = std::clamp<int>(d.n, 0, MaxNotes);
  for(int i = 0; i < n; ++i) x[i] = d.iv[i];
  for(int k = 0; k < std::clamp(inversion, 0, n - 1); ++k) { std::sort(x, x + n); x[0] += 12; }
  std::sort(x, x + n);
  if(v == Voicing::Drop2 && n >= 3) x[n - 2] -= 12;
  if(v == Voicing::Drop3 && n >= 4) x[n - 3] -= 12;
  if(v == Voicing::Spread) for(int i = 1; i < n; i += 2) x[i] += 12;
  if(v == Voicing::Open) x[0] -= 12;
  for(int i = 0; i < n; ++i) { int p = key + x[i]; while(p > 127) p -= 12; while(p < 0) p += 12; x[i] = p; }   // fold into range by octaves
  std::sort(x, x + n);
  int m = 0;
  for(int i = 0; i < n; ++i) { if(m && out[m - 1] == x[i]) continue; out[m++] = int8_t(x[i]); }
  return m;
}
// SCALE mode: shapes are stacks of scale degrees, so the chord quality follows the scale (C minor: C=m7, Eb=maj7, G=m7...).
struct Shape { const char *name; int8_t n; int8_t deg[MaxNotes]; };   // scale steps above the held key's degree
inline constexpr Shape Shapes[] = {
  {"TRIAD", 3, {0, 2, 4}}, {"7TH", 4, {0, 2, 4, 6}}, {"9TH", 5, {0, 2, 4, 6, 8}}, {"11TH", 6, {0, 2, 4, 6, 8, 10}},
  {"9 no5", 4, {0, 2, 6, 8}}, {"ADD9", 4, {0, 2, 4, 8}}, {"SUS2", 3, {0, 1, 4}}, {"SUS4", 3, {0, 3, 4}},
  {"7SUS4", 4, {0, 3, 4, 6}}, {"4THS x3", 3, {0, 3, 6}}, {"4THS x4", 4, {0, 3, 6, 9}}, {"5THS x3", 3, {0, 4, 8}},
  {"6TH", 4, {0, 2, 4, 5}}, {"CLUSTER", 3, {0, 1, 2}},
};
constexpr int ShapeCount = int(sizeof(Shapes) / sizeof(Shapes[0]));

// Converts a scale shape to semitone intervals for one key. The key is first snapped down into the scale.
// mask: 12-bit scale mask (bit r = root + r semitones is in the scale). Returns a Def usable by build().
inline Def fromScale(int key, int root, uint16_t mask, const Shape &s) {
  int deg[12], nd = 0; for(int r = 0; r < 12; ++r) if(mask >> r & 1) deg[nd++] = r;
  Def d{s.name, Group::Stack, s.n, {}}; if(!nd) { d.n = 1; return d; }
  const int rel = ((key - root) % 12 + 12) % 12; int i0 = 0; for(int i = 0; i < nd; ++i) if(deg[i] <= rel) i0 = i;
  const int base = deg[i0];
  for(int k = 0; k < s.n; ++k) { const int j = i0 + s.deg[k]; d.iv[k] = int8_t(deg[j % nd] + 12 * (j / nd) - base - (rel - base)); }
  return d;
}
}  // namespace xs::arp::chords
