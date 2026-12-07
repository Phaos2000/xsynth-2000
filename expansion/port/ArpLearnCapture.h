// GPL-2.0-or-later. Coherent bounded RT-to-controller held-note capture.
#pragma once
#include "Arp.h"
#include <atomic>
namespace xs::arp::learn {
static_assert(chords::MaxNotes==7);
static_assert(std::atomic<uint64_t>::is_always_lock_free);
inline constexpr uint64_t Mask=(uint64_t(1)<<52)-1;
inline bool valid(const UserChordMemory&c){
  if(c.count<2||c.count>chords::MaxNotes||c.intervals[0]!=0)return false;
  for(int i=1;i<c.count;++i)if(c.intervals[i]<=c.intervals[i-1])return false;
  for(int i=c.count;i<chords::MaxNotes;++i)if(c.intervals[i])return false;
  return true;
}
inline uint64_t pack(const UserChordMemory&c){
  if(!valid(c))return 0;
  uint64_t bits=c.count;
  for(int i=0;i<chords::MaxNotes;++i)bits|=uint64_t(c.intervals[i])<<(3+7*i);
  return bits;
}
inline bool unpack(uint64_t bits,UserChordMemory&out){
  if(bits>Mask)return false;
  UserChordMemory c;c.count=uint8_t(bits&7);
  for(int i=0;i<chords::MaxNotes;++i)c.intervals[i]=int8_t((bits>>(3+7*i))&127);
  if(!valid(c))return false;
  out=c;return true;
}
struct Snapshot {uint64_t bits=0,generation=0;};
class Capture {
  std::atomic<uint64_t> sequence{0},bits{0},generation{0};
public:
  // One writer: audio processing or quiescent lifecycle reset.
  void publish(uint64_t gen,const UserChordMemory&c){
    sequence.fetch_add(1);bits.store(pack(c));generation.store(gen);sequence.fetch_add(1);
  }
  Snapshot read()const{
    for(int i=0;i<4;++i){auto seq=sequence.load();if(seq&1)continue;
      Snapshot s{bits.load(),generation.load()};if(sequence.load()==seq)return s;}
    return {};
  }
};
}
