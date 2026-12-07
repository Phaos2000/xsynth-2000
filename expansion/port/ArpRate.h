// GPL-2.0-or-later. Named ARP divisions, including the existing host selector order.
#pragma once
#include <algorithm>
#include <cmath>
namespace xs {
inline constexpr double ArpRateBeats[]={2,1,2./3,.75,.5,1./3,.375,.25,1./6,.125,1./12,.0625};
namespace arp {
// A pattern stores float beats. Only the twelve released divisions can be
// recalled through a host parameter or offset by a named-grid matrix route.
inline int slotRateIndex(double beats){
  for(int i=0;i<12;++i)if(std::abs(beats-ArpRateBeats[i])<=2.e-7*ArpRateBeats[i])return i;
  return -1;
}
inline double modulatedRate(double base,double offset){
  if(offset==0.)return base;
  // The published host selector interleaves dotted and triplet divisions.
  // A positive matrix depth advances in actual speed order.
  constexpr int slowToFast[]={0,1,3,2,4,6,5,7,8,9,10,11};
  const int division=slotRateIndex(base);
  for(int rank=0;rank<12;++rank)if(slowToFast[rank]==division){
    const int shift=int(std::round(11.*std::clamp(offset,-1.,1.)));
    const int target=slowToFast[std::clamp(rank+shift,0,11)];
    return target==division?base:ArpRateBeats[target];
  }
  return base;
}
}
}
