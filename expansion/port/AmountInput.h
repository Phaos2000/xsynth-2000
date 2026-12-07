// GPL-2.0-or-later. Editor-only musical stepping; automation/DSP stay continuous.
#pragma once
#include "ExpansionParameters.h"
namespace xs::amountInput {
constexpr double semitoneRange(int destination){return destination==0||destination==3?48.:destination==40?2.:0.;}
template<class S>inline double range(const S&s,int id,const std::array<uint8_t,MatrixSlots>&targets={}){int slot=matrixSlot(id);return slot>=0&&id==matrixId(slot,2)?semitoneRange(effectiveRouteDestination(routeDestination(s,slot),targets[slot])):0.;}
inline double semitones(double value,double range){return (value*2-1)*range;}
inline double normalized(double semitones,double range){return std::clamp((semitones/range+1)*.5,0.,1.);}
inline double snap(double value,double range){return normalized(std::round(semitones(value,range)),range);}
inline double drag(double start,double pixels,double scale,bool fine,double range){return fine?std::clamp(start+pixels/(scale*200*range),0.,1.):snap(start+pixels/(scale*200),range);}
inline double wheel(double value,double ticks,bool fine,double range){return fine?std::clamp(value+ticks/(200*range),0.,1.):normalized(std::round(semitones(value,range))+ticks,range);}
}
