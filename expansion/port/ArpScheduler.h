// GPL-2.0-or-later. Sample-accurate boundaries for the plug-in's bounded ARP chunks.
#pragma once
#include "ExpansionParameters.h"
#include <algorithm>
namespace xs::arp {
inline constexpr bool chunkRelevant(int id) {
  return arpParameter(id)||id==Sustain||id==AllNotesOff||id==AllSoundsOff||id==MorphSnapshots; // may activate a MORPH plan targeting ARP settings
}
// Called after applying automation at sample. Split before future ARP-affecting
// events; continuous ramps must be sampled until their next point.
template<class Lane> int chunkSamples(const Lane*lanes,int count,int sample,int remaining) {
  int n=std::min(64,remaining);
  for(int i=0;i<count;++i){
    const auto&lane=lanes[i];
    if(!lane.available||!chunkRelevant(lane.id))continue;
    if(lane.continuous)n=std::min(n,1);
    else n=std::min(n,std::max(1,lane.offset-sample));
  }
  return n;
}
}
