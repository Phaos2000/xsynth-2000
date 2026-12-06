// ARP chord memory: table sanity, every voicing/inversion is sorted and in range, SCALE shapes follow the scale.
#include "ArpChords.h"
#include <cstdio>
#include <algorithm>
#include <cstring>
using namespace xs::arp::chords;
static int fails = 0;
static void check(bool ok, const char *what) { if(!ok) { std::printf("FAIL %s\n", what); ++fails; } }
int main() {
  for(auto &d : Table) {
    check(d.n >= 2 && d.n <= MaxNotes && d.iv[0] == 0 && std::strlen(d.name) <= 16, d.name);
    for(int i = 1; i < d.n; ++i) check(d.iv[i] > d.iv[i - 1], d.name);
    for(int key : {0, 60, 127}) for(int v = 0; v < int(Voicing::Count); ++v) for(int inv = 0; inv < 8; ++inv) {
      int8_t o[MaxNotes]; const int m = build(key, d, Voicing(v), inv, o);
      int pcs = 0; { int seen = 0; for(int i = 0; i < d.n; ++i) seen |= 1 << (d.iv[i] % 12); for(; seen; seen &= seen - 1) ++pcs; }
      check(m >= 1 && m <= d.n && (key != 60 || m >= std::min(2, pcs)), d.name);   // octave-only chords may fold to one note
      for(int i = 0; i < m; ++i) check(o[i] >= 0, d.name);
      for(int i = 1; i < m; ++i) check(o[i] > o[i - 1], d.name);
    }
  }
  for(int i = 0; i < Count; ++i) for(int j = i + 1; j < Count; ++j) check(std::strcmp(Table[i].name, Table[j].name) != 0, Table[i].name);
  // C minor 7TH shape on every scale degree: m7, m7b5, maj7, m7, m7, maj7, 7
  const int want[7][4] = {{0, 3, 7, 10}, {0, 3, 6, 10}, {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 3, 7, 10}, {0, 4, 7, 11}, {0, 4, 7, 10}};
  const int keys[7] = {48, 50, 51, 53, 55, 56, 58};
  for(int k = 0; k < 7; ++k) { const Def d = fromScale(keys[k], 0, 0x5AD, Shapes[1]); for(int i = 0; i < 4; ++i) check(d.iv[i] == want[k][i], "scale 7TH"); }
  { const Def d = fromScale(49, 0, 0x5AD, Shapes[0]); int8_t o[MaxNotes]; build(49, d, Voicing::Close, 0, o); check(o[0] == 48 && o[1] == 51 && o[2] == 55, "off-scale key snaps down"); }
  std::printf("arp chords: %d chords, %d failures\n", Count, fails);
  return fails != 0;
}
