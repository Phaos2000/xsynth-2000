// GPL-2.0-or-later. New-instance choice, never decoder or saved-value defaults.
#pragma once
#include "Core.h"
namespace xs {
inline constexpr double NominalAmpDefault=.5;
// New instances use the audit-appendix behavior: even-octave HZ cutoff (fully
// open, no keytrack), clean-at-zero distortion law with ADAA. Saved states,
// presets and imports keep their decoder defaults (the legacy behavior).
inline State newInstanceState(){auto s=defaults();s[23]=NominalAmpDefault;
  s[CutoffLaw]=1;s[Keytrack]=0;s[21]=1;s[DistLaw]=1;s[DistQuality]=.5;return s;}
// Reset/paste value for one control, consistent with the patch's own laws, so a
// reset on a legacy patch never mixes in new-law defaults.
template<class S>inline double defaultFor(int id,const S&s){
  if(id==CutoffLaw||id==DistLaw)return s[id];
  if(s[CutoffLaw]<.5&&(id==Keytrack||id==21))return defaults()[id];
  if(s[DistLaw]<.5&&id==DistQuality)return defaults()[id];
  return newInstanceState()[id];
}
}
