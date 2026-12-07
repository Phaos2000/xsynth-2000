// GPL-2.0-or-later. Stable expansion IDs. 0..33 retain their previous meanings.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "ArpChords.h"
#include "ArpRate.h"
namespace xs {
enum Param : int {
  Engine1=34, Engine2, XMode, XDirection, XDepth, MixerMode, FilterType, Keytrack,
  LfoClock, LfoPhase, LfoPolarity, LfoRandom, Curve1, Velocity1, Curve2, Velocity2,
  Loop2, VoiceMode, Voices, GlideMode, BendRange, MasterTune, Pressure, Division,
  MatrixFirst, PreviousCount=MatrixFirst+18, ExpandedDestinationFirst=PreviousCount, PreUnisonCount=ExpandedDestinationFirst+6, Unison=PreUnisonCount, Detune, DetuneRouteFirst, PreFourLfoCount=DetuneRouteFirst+6, ExtraLfoFirst=PreFourLfoCount, NewMatrixFirst=ExtraLfoFirst+27, NewDestinationFirst=NewMatrixFirst+18, SourceExtensionFirst=NewDestinationFirst, PreWavetableCount=SourceExtensionFirst+12, OscSourceFirst=PreWavetableCount, PositionRouteFirst=OscSourceFirst+12, RasterFirst=PositionRouteFirst+12, PreWidthCount=RasterFirst+2, Width=PreWidthCount, PrePedalCount=Width+1, Sustain=PrePedalCount, Sostenuto, PreDualCount=Sostenuto+1, Eg2Sync=PreDualCount, Eg2Rate, VcfBCutoff, VcfBResonance, VcfBKeytrack, VcfBType, VcfBSlope, VcfRoute, BFilterRouteFirst, PreDistortionCount=BFilterRouteFirst+12, DistMode=PreDistortionCount, DistDrive, DistMix, DistPlace, PreVoicesCount, VoicesExtension=PreVoicesCount, PreAuditCount,
  // 2026-12 audit appendix. Every decoder default below reproduces the previous sound.
  CutoffLaw=PreAuditCount, VcfBFollow, DistLaw, DistQuality, DistOutput, Eg1Shape, Eg2Shape, Eg1Range, Eg2Range, SustainRouteFirst, PitchLimit=SustainRouteFirst+12, LfoTargetFirst, PreMorphCount=LfoTargetFirst+12,
  // MORPH (2026-12): host parameters of the snapshot morph; inert until a snapshot exists.
  MorphFirst=PreMorphCount, MorphPosition=MorphFirst, MorphSource, MorphDepth, MorphCurve, MorphSnapshots, MorphSwitch, MorphGlide, MorphImpulse, MorphYPosition, MorphYSource, MorphEnd,
  // 2026-11-08 matrix line (installed plugin), appended after MORPH:
  // drive extension and 4 LFOs x 5 features (delay, fade in, skew, start phase, run).
  PreMatrixLineCount=MorphEnd, DriveExtension=PreMatrixLineCount, LfoFeaturesFirst, LfoFeaturesEnd=LfoFeaturesFirst+20,
  // ARP: per-slot matrix source extension (0 follow, 1 Arp Mod A, 2 Arp Mod B), then the arp's host parameters.
  ArpSourceFirst=LfoFeaturesEnd, ArpFirst=ArpSourceFirst+12, ArpState=ArpFirst, ArpOrder, ArpRate, ArpOctaves, ArpOctOrder, ArpGate, ArpSwing, ArpChance,
  ArpVelocity, ArpRestart, ArpFill, ArpTranspose, ArpScaleRoot, ArpScale, ArpNoteMode, ArpAccent, ArpSlot,
  ArpChord, ArpChordMode, ArpChordShape, ArpChordVoice, ArpChordInv, ArpEnd, MorphSourceExtension=ArpEnd, MorphYSourceExtension, Count
};
constexpr int oscParam(int oscillator,int field){return OscSourceFirst+oscillator*6+field;}
static_assert(PreDistortionCount==196&&DistMode==196&&DistPlace==199&&PreVoicesCount==200&&VoicesExtension==200&&PreAuditCount==201,"appended IDs preserve all existing encodings");
static_assert(CutoffLaw==201&&SustainRouteFirst==210&&PitchLimit==222&&LfoTargetFirst==223&&PreMorphCount==235,"audit appendix IDs are permanent");
static_assert(MorphFirst==235&&MorphEnd-MorphFirst==10,"MORPH block: position, source, depth, curve, snapshots, switch, glide, impulse, Y position, Y source");
static_assert(PreMatrixLineCount==245&&DriveExtension==245&&LfoFeaturesFirst==246&&LfoFeaturesEnd==266,"matrix-line IDs follow the MORPH block");
static_assert(ArpSourceFirst==266&&ArpFirst==278&&ArpEnd-ArpFirst==22&&ArpEnd==300&&Count==302,"ARP block: 12 source extensions, then state..slot, then chord mode");
// Host-only performance input. XSED7 and every patch array still end at Count.
constexpr int MidiExpression = 302, HostParameterCount = MidiExpression + 1;
constexpr double DefaultMidiExpression = 1.;
static_assert(MidiExpression == Count, "CC11 follows the published patch parameters");
constexpr int LegacyCount=32, AllNotesOff=32, AllSoundsOff=33;
constexpr int NativeWidth=992, NativeHeight=568;
constexpr int LegacySourceCount=11, SourceCount=16, MatrixSlots=12, LegacyDestinationCount=18, EstablishedDestinationCount=41, HistoricalDestinationCount=48, LfoModifierDestinationFirst=48, DestinationCount=64;
// 0..47 are parameter-encoded destinations; 48..63 (LFO modifiers) are selected
// per slot through the document matrix targets.
// Matrix-only targets after the per-voice destinations: LFO2..4 Rate/Phase/Polarity.
// They are global (not per voice), so the per-voice arrays stay DestinationCount wide.
constexpr int LfoGlobalDestinationEnd=DestinationCount+9;
// ARP destinations are global scheduling controls, not voice-array indices.
// The existing 64-bit destination masks, host selectors and all old IDs stay fixed.
enum GlobalArpDestination : int {ArpGateDestination=LfoGlobalDestinationEnd,
 ArpChanceDestination, ArpAccentDestination, ArpDestinationEnd};
// Global DIST controls share the document selector without widening any voice mask.
enum GlobalDistortionDestination : int {DistMixDestination=ArpDestinationEnd,
 DistOutputDestination, DistDriveDestination, DistDestinationEnd};
// Document-only per-note controls beyond the original 64-bit voice mask.
enum VoiceDocumentDestination : int {VcfBKeytrackDestination=DistDestinationEnd, VoiceDocumentDestinationEnd};
enum ArpTimingDestination : int {ArpRateDestination=VoiceDocumentDestinationEnd, ArpSwingDestination, ArpTimingDestinationEnd};
enum GlobalVoiceDestination : int {UnisonWidthDestination=ArpTimingDestinationEnd, GlobalVoiceDestinationEnd};
enum GlobalAmpDestination : int {AmpVolumeDestination=GlobalVoiceDestinationEnd, AmpDestinationEnd};
// These depths belong to each sounding note. LFO rate, phase and polarity remain global.
enum DirectLfoDepthDestination : int {Lfo2PitchDepthDestination=AmpDestinationEnd, Lfo2FilterDepthDestination,
 Lfo3PitchDepthDestination, Lfo3FilterDepthDestination, Lfo4PitchDepthDestination, Lfo4FilterDepthDestination,
 DirectLfoDepthDestinationEnd, RouteDestinationCount=DirectLfoDepthDestinationEnd};
constexpr bool directLfoDepthDestination(int d){return d>=Lfo2PitchDepthDestination&&d<DirectLfoDepthDestinationEnd;}
constexpr int ArpDestinationFirst=ArpGateDestination;
constexpr bool arpDestination(int d){return (d>=ArpDestinationFirst&&d<ArpDestinationEnd)||d==ArpRateDestination||d==ArpSwingDestination;}
constexpr bool distortionDestination(int d){return d>=DistMixDestination&&d<DistDestinationEnd;}
constexpr bool lfoGlobalDestination(int d){return d>=DestinationCount&&d<LfoGlobalDestinationEnd;}
constexpr bool documentMatrixTarget(int d){return (d>=LfoModifierDestinationFirst&&d<DestinationCount)||arpDestination(d)||distortionDestination(d)||d==VcfBKeytrackDestination||d==UnisonWidthDestination||d==AmpVolumeDestination||directLfoDepthDestination(d);}
constexpr bool validDocumentMatrixTarget(int d){return d==0||documentMatrixTarget(d);}
constexpr bool arpMatrixSourceAllowed(int s){return s==0||s==1||(s>=6&&s<=8)||(s>=10&&s<=13);}
// A global shaper can also consume ARP outputs without feeding the scheduler.
constexpr bool distortionMatrixSourceAllowed(int s){return arpMatrixSourceAllowed(s)||s==14||s==15;}
constexpr bool matrixSourceAllowed(int target,int source){
 if(arpDestination(target))return arpMatrixSourceAllowed(source);
 return !(distortionDestination(target)||target==UnisonWidthDestination||target==AmpVolumeDestination)||distortionMatrixSourceAllowed(source);
}
static_assert(DestinationCount==64&&ArpDestinationFirst==73&&DistMixDestination==76&&VcfBKeytrackDestination==79&&ArpRateDestination==80&&ArpSwingDestination==81&&UnisonWidthDestination==82&&AmpVolumeDestination==83&&Lfo2PitchDepthDestination==84&&Lfo4FilterDepthDestination==89&&RouteDestinationCount==90);

inline constexpr const char *Sources[]={"OFF","LFO 1","EG1","EG2","Velocity","Key","Mod Wheel","Pressure","Pitch Bend","Note Random","Constant","LFO 2","LFO 3","LFO 4","Arp Mod A","Arp Mod B"};
inline constexpr const char *Destinations[]={"VCO1 Pitch","VCO1 Shape / Position","VCO1 Level","VCO2 Pitch","VCO2 Shape / Position","VCO2 Level","XMOD Depth","Mixer Balance","VCF Cutoff","VCF Resonance","LFO1 Rate (global)","LFO Depth (Legacy Both)","EG1 Attack","EG1 Decay","EG1 Release","EG2 Attack","EG2 Decay","EG2 Release",
 "VCO1 Wave","VCO2 Wave","XMOD Mode","XMOD Direction","Mixer Mode","VCF Type","VCF Slope","VCF Keytrack","LFO1 Phase (global)","LFO1 Polarity (global)","LFO Pitch Depth","LFO Filter Depth","EG1 Pitch Depth","EG1 Filter Depth","EG1 Velocity","EG1 Curve","EG2 Pitch Depth","EG2 Filter Depth","EG2 Velocity","EG2 Curve","EG2 Loop","Glide Time","Master Tune","Unison Detune","VCO1 Shape / Position","VCO2 Shape / Position","VCF B Cutoff","VCF B Resonance","EG1 Sustain","EG2 Sustain",
 "LFO 1 Delay","LFO 1 Fade In","LFO 1 Skew","LFO 1 Start Phase","LFO 2 Delay","LFO 2 Fade In","LFO 2 Skew","LFO 2 Start Phase","LFO 3 Delay","LFO 3 Fade In","LFO 3 Skew","LFO 3 Start Phase","LFO 4 Delay","LFO 4 Fade In","LFO 4 Skew","LFO 4 Start Phase",
 "LFO2 Rate","LFO2 Phase","LFO2 Polarity","LFO3 Rate","LFO3 Phase","LFO3 Polarity","LFO4 Rate","LFO4 Phase","LFO4 Polarity", "ARP Gate","ARP Chance","ARP Accent","DIST Mix","DIST Output","DIST Drive","VCF B Keytrack","ARP Rate","ARP Swing","Unison Width","AMP Volume",
 "LFO2 Pitch Depth","LFO2 Filter Depth","LFO3 Pitch Depth","LFO3 Filter Depth","LFO4 Pitch Depth","LFO4 Filter Depth"};
static_assert(sizeof Destinations/sizeof *Destinations==RouteDestinationCount);
inline constexpr int DestinationParams[]={0,1,-1,2,3,-1,XDepth,7,21,22,4,5,9,10,12,15,16,18,
 24,25,XMode,XDirection,MixerMode,FilterType,28,Keytrack,LfoPhase,LfoPolarity,5,6,13,14,Velocity1,Curve1,19,20,Velocity2,Curve2,Loop2,8,MasterTune,Detune,OscSourceFirst+3,OscSourceFirst+9,VcfBCutoff,VcfBResonance,11,17};
// Stable saved identities1/4 and historical aliases42/43 share one visible
// source-aware destination. Never renumber the published destination space.
constexpr int shapePositionIdentity(int destination){return destination==42?1:destination==43?4:destination;}
template<class S>inline int renderDestination(const S&s,int destination){
 int unified=shapePositionIdentity(destination);
 if(unified==1||unified==4){int oscillator=unified==1?0:1;return s[oscParam(oscillator,0)]>=.25?42+oscillator:unified;}
 return destination;
}
// The old Drive parameter remains0..100%. Extension adds0..100%, so recorded compound sweeps remain continuous.
template<class S>inline double effectiveDrive(const S&s){return s[DistDrive]+s[DriveExtension];}
constexpr int lfoFeature(int lfo,int field){return LfoFeaturesFirst+lfo*5+field;}
inline constexpr const char* LfoFeatureNames[]={"DELAY","FADE IN","SKEW","START PHASE"};
inline constexpr const char* LfoRunNames[]={"FREE","RETRIG","1x","2x","4x","8x","HOST"};
constexpr int lfoOwner(int id){return id>=ExtraLfoFirst&&id<NewMatrixFirst?(id-ExtraLfoFirst)/9+1:0;}
inline double lfoTime(double n,int field=0){return std::expm1(std::log(field?10001.:5001.)*n)*.001;}
template<class S>inline int lfoRunChoice(const S&s,int lfo){int k=int(std::round(s[lfoFeature(lfo,4)]*4));if(k)return k+1;int phase=int(std::round(s[lfo?ExtraLfoFirst+(lfo-1)*9+5:LfoPhase]*2));return phase==2?6:phase;}
inline constexpr int UnisonCounts[]={1,2,4,8};
// Keep the six normalized selector positions. Voice maximum is 32 (user decision
// 2026-12-05, cut from 64); stored values keep their encoding and the old 64
// and historical 128 positions resolve to 32.
inline constexpr int VoiceCounts[]={1,2,4,8,16,32};
inline constexpr int VoiceChoices[]={1,2,4,8,16,32};
inline constexpr int BendRanges[]={0,1,2,3,4,5,7,12,24,48};
inline constexpr double DivisionBeats[]={32,16,8,4,2,1,.5,.25,.125,.0625};
inline constexpr const char *DivisionNames[]={"8/1","4/1","2/1","1/1","1/2","1/4","1/8","1/16","1/32","1/64"};
// Reuse the established 30 straight/dotted/triplet divisions, in ascending time order.
inline const std::array<int,30>& lfoTimeDivisions(){static constexpr auto order=[](){std::array<int,30>a{};for(int i=0;i<30;++i)a[i]=i;auto duration=[](int k){return DivisionBeats[k/3]*(k%3==1?1.5:k%3==2?2./3:1.);};for(int i=1;i<30;++i){int k=a[i],j=i;while(j&&duration(a[j-1])>duration(k)){a[j]=a[j-1];--j;}a[j]=k;}return a;}();return order;}
inline int lfoTimeDivision(double n){int k=int(std::round(n*30));return k?lfoTimeDivisions()[std::clamp(k-1,0,29)]:-1;}
inline double lfoTimeBeats(double n){int k=lfoTimeDivision(n);return k<0?0:DivisionBeats[k/3]*(k%3==1?1.5:k%3==2?2./3:1.);}
inline void lfoTimeRatioText(double n,char*out,size_t size){int k=lfoTimeDivision(n);if(k<0)std::snprintf(out,size,"OFF");else std::snprintf(out,size,"%s%s",DivisionNames[k/3],k%3==1?"D":k%3==2?"T":"");}

struct ExtraSpec { const char *name; int steps; double initial; const char *choices; };
inline constexpr ExtraSpec extraSpecs[]={
 {"VCO1 engine",1,0,"CLASSIC|CLEAN"},{"VCO2 engine",1,0,"CLASSIC|CLEAN"},
 {"XMOD mode",2,0,"OFF|FM|PM"},{"XMOD direction",1,0,"1 > 2|2 > 1"},
 {"XMOD depth",0,0,nullptr},{"Mixer mode",5,0,"BAL|SUM|RING|AM|XOR|DIFF"},
 {"VCF type",3,0,"LP|HP|BP|NOTCH"},{"VCF keytrack",0,1,nullptr},
 {"LFO clock",1,0,"Hz|Sync"},{"LFO phase",2,0,"FREE|KEY|HOST"},
 {"LFO polarity",1,0,"BI|UNI"},{"LFO digital wave",2,0,"CLASSIC|S&H|SMOOTH"},
 {"EG1 curve",2,.5,"LINEAR|EXP|EASE"},{"EG1 velocity",0,0,nullptr},
 {"EG2 curve",2,.5,"LINEAR|EXP|EASE"},{"EG2 velocity",0,0,nullptr},
 {"EG2 loop",2,0,"OFF|A-D|A-D-R"},{"Voice mode",2,0,"MONO RETRIG|MONO LEGATO|POLY"},
 {"Voice count",5,.6,"1|2|4|8|16|32"},{"Glide mode",3,1./3,"OFF|ALWAYS|LEGATO|NON-LEGATO"},
 {"Pitch bend range",9,7./9,"0|1|2|3|4|5|7|12|24|48"},
 {"Master tune",0,.5,nullptr},{"Channel pressure",0,0,nullptr},
 {"LFO division",29,15./29,nullptr}
};
constexpr bool legacyDestination(int id) {return id>=MatrixFirst && id<PreviousCount && (id-MatrixFirst)%3==1;}
constexpr bool expandedDestination(int id) {return id>=ExpandedDestinationFirst && id<PreUnisonCount;}
constexpr int legacyDestinationId(int slot) {return MatrixFirst+slot*3+1;}
// New IDs: 0 follows the historical parameter; (index+1)/41 selects index 0..40.
// Any live write to the historical parameter releases the override, even a repeat.
template<class S> inline int effectiveDestination(const S&s,int slot) {
 if(s[DetuneRouteFirst+slot]>=.5)return EstablishedDestinationCount;
 int extended=int(std::round(s[ExpandedDestinationFirst+slot]*EstablishedDestinationCount));
 return extended?extended-1:int(std::round(s[legacyDestinationId(slot)]*(LegacyDestinationCount-1)));
}
inline constexpr int LfoBaseIds[]={4,5,6,26,LfoClock,LfoPhase,LfoPolarity,LfoRandom,Division};
constexpr int lfoParam(int lfo,int field){return lfo?ExtraLfoFirst+(lfo-1)*9+field:LfoBaseIds[field];}
constexpr int directLfoDepthParameter(int d){
 return directLfoDepthDestination(d)?lfoParam(1+(d-Lfo2PitchDepthDestination)/2,1+(d-Lfo2PitchDepthDestination)%2):-1;
}
constexpr int lfoField(int id){for(int f=0;f<9;++f)if(LfoBaseIds[f]==id)return f;return -1;}
constexpr int lfoBase(int id){return id>=ExtraLfoFirst&&id<NewMatrixFirst?LfoBaseIds[(id-ExtraLfoFirst)%9]:id;}
constexpr int matrixId(int slot,int field=0){return (slot<6?MatrixFirst+slot*3:NewMatrixFirst+(slot-6)*3)+field;}
constexpr int matrixSlot(int id){return id>=MatrixFirst&&id<PreviousCount?(id-MatrixFirst)/3:id>=NewMatrixFirst&&id<NewDestinationFirst?6+(id-NewMatrixFirst)/3:-1;}
constexpr int effectiveRouteDestination(int historical,int extended){return documentMatrixTarget(extended)?extended:historical;}
constexpr int lfoModifierParameter(int destination){return destination>=LfoModifierDestinationFirst&&destination<DestinationCount?lfoFeature((destination-LfoModifierDestinationFirst)/4,(destination-LfoModifierDestinationFirst)%4):-1;}
constexpr bool matrixSource(int id){int slot=matrixSlot(id);return slot>=0&&id==matrixId(slot);}
constexpr bool matrixDestination(int id){int slot=matrixSlot(id);return slot>=0&&id==matrixId(slot,1);}
template<class S> inline int effectiveSource(const S&s,int slot){int arp=int(std::round(s[ArpSourceFirst+slot]*2));if(arp)return 13+arp;int ext=int(std::round(s[SourceExtensionFirst+slot]*3));return ext?10+ext:int(std::round(s[matrixId(slot)]*10));}
template<class S> inline int baseRouteDestination(const S&s,int slot){int sustain=int(std::round(s[SustainRouteFirst+slot]*2));if(sustain)return 45+sustain;int secondary=int(std::round(s[BFilterRouteFirst+slot]*2));if(secondary)return 43+secondary;int position=int(std::round(s[PositionRouteFirst+slot]*2));return position?41+position:slot<6?effectiveDestination(s,slot):int(std::round(s[matrixId(slot,1)]*41));}
// LFO targets: a Rate/Phase/Polarity route may point at LFO2..4 instead of the global LFO1.
template<class S> inline int routeDestination(const S&s,int slot){int d=baseRouteDestination(s,slot);if(d!=10&&d!=26&&d!=27)return d;int lfo=int(std::round(std::clamp(double(s[LfoTargetFirst+slot]),0.,1.)*3));return lfo?DestinationCount+(lfo-1)*3+(d==10?0:d==26?1:2):d;}
constexpr int lfoTargetBase(int destination){constexpr int base[]={10,26,27};return lfoGlobalDestination(destination)?base[(destination-DestinationCount)%3]:destination;}
constexpr int lfoTargetIndex(int destination){return lfoGlobalDestination(destination)?(destination-DestinationCount)/3+1:0;}
constexpr int routeTargetParam(int destination){constexpr int field[]={0,5,6};return lfoGlobalDestination(destination)?lfoParam(lfoTargetIndex(destination),field[(destination-DestinationCount)%3]):-1;}
constexpr bool sourceExtension(int id){return id>=SourceExtensionFirst&&id<PreWavetableCount;}
constexpr bool arpSourceExtension(int id){return id>=ArpSourceFirst&&id<ArpFirst;}
constexpr int MorphHostSourceCount=14, MorphUiSourceCount=16;
constexpr bool morphBaseSource(int id){return id==MorphSource||id==MorphYSource;}
constexpr bool morphSourceExtension(int id){return id==MorphSourceExtension||id==MorphYSourceExtension;}
constexpr int morphExtensionId(int id){return id==MorphYSource?MorphYSourceExtension:MorphSourceExtension;}
template<class S> inline int effectiveMorphSource(const S&s,int id){
 int ext=int(std::round(s[morphExtensionId(id)]*2));
 return ext?MorphHostSourceCount-1+ext:int(std::round(s[id]*(MorphHostSourceCount-1)));
}
template<class Change> inline void writeMorphSource(Change change,int id,int source){
 if(!morphBaseSource(id)||source<0||source>=MorphUiSourceCount)return;
 if(source>=MorphHostSourceCount){change(morphExtensionId(id),(source-MorphHostSourceCount+1)/2.);return;}
 change(morphExtensionId(id),0.);change(id,source/double(MorphHostSourceCount-1));
}
constexpr bool arpParameter(int id){return id>=ArpFirst&&id<ArpEnd;}
// One place that turns a source identity (0..SourceCount-1) into parameter writes: legacy /10 value,
// LFO 2..4 extension, Arp Mod A/B extension. change(id, normalized).
template<class F> inline void writeSource(F &&change,int slot,int source){
 if(source>=14){change(SourceExtensionFirst+slot,0.);change(ArpSourceFirst+slot,(source-13)/2.);return;}
 change(ArpSourceFirst+slot,0.);
 if(source<LegacySourceCount){change(SourceExtensionFirst+slot,0.);change(matrixId(slot),source/10.);}
 else change(SourceExtensionFirst+slot,(source-10)/3.);
}
inline constexpr const char *ArpRateNames="1/2|1/4|1/4T|1/8D|1/8|1/8T|1/16D|1/16|1/16T|1/32|1/32T|1/64";
inline constexpr const char *ArpOrderNames="UP|DOWN|UP-DOWN|UP-DN INCL|DOWN-UP|AS PLAYED|RANDOM|RANDOM ONCE|WALK|CONVERGE|DIVERGE|THUMB|PINKY|CHORD|SEQ";
inline constexpr const char *ArpScaleNames="CHROMATIC|MAJOR|MINOR|DORIAN|PHRYGIAN|LYDIAN|MIXOLYDIAN|LOCRIAN|HARM MINOR|MEL MINOR|PENTA MAJOR|PENTA MINOR|BLUES|WHOLE TONE|HIRAJOSHI";
inline double arpGate(double n){return .01+1.99*n;}     // global gate scale 1 %..200 %
inline double arpSwing(double n){return .5+.25*n;}      // 50 %..75 %
inline constexpr int stepsFor(int id) {
 if((id>=ArpSourceFirst&&id<ArpFirst)||morphSourceExtension(id))return 2;
 if(id>=ArpFirst&&id<ArpEnd){constexpr int steps[]={2,14,11,3,3,0,0,0,2,2,1,48,11,14,1,0,3,arp::chords::Count+arp::chords::UserSlots,1,arp::chords::ShapeCount-1,int(arp::chords::Voicing::Count)-1,6};return steps[id-ArpFirst];}

 if(id>=LfoFeaturesFirst&&id<LfoFeaturesEnd)return (id-LfoFeaturesFirst)%5==4?4:0;
 if(id==DriveExtension)return 0;

 if(id>=MorphFirst&&id<MorphEnd){constexpr int steps[]={0,13,0,3,3,2,0,9,0,13};return steps[id-MorphFirst];}
 if(id>=LfoTargetFirst&&id<PreMorphCount)return 3;
 if(id>=SustainRouteFirst&&id<PitchLimit)return 2;
 if(id==PitchLimit)return 1;
 if(id==CutoffLaw||id==DistLaw||id==Eg1Range||id==Eg2Range)return 1;
 if(id==VcfBFollow||id==DistQuality||id==Eg1Shape||id==Eg2Shape)return 2;
 if(id==DistOutput)return 0;
 if(id==VoicesExtension)return 2;
 if(id==DistMode)return 10;
 if(id==DistPlace)return 1;
 if(id==Eg2Sync)return 3;
 if(id==Eg2Rate)return 9;
 if(id==VcfBType)return 3;
 if(id==VcfBSlope)return 1;
 if(id==VcfRoute)return 4;
 if(id>=BFilterRouteFirst&&id<PreDistortionCount)return 2;
 if(id==Sustain||id==Sostenuto)return 1;
 if(id==Width)return 0;
 if(id>=RasterFirst&&id<PreWidthCount)return 1;
 if(id>=PositionRouteFirst&&id<RasterFirst)return 2;
 if(id>=OscSourceFirst&&id<PositionRouteFirst){constexpr int steps[]={2,65535,15,0,2,1};return steps[(id-OscSourceFirst)%6];}
 if(id>=ExtraLfoFirst&&id<NewMatrixFirst)return stepsFor(lfoBase(id));
 if(sourceExtension(id))return 3;
 if(id>=NewMatrixFirst&&id<NewDestinationFirst)return (id-NewMatrixFirst)%3==0?10:(id-NewMatrixFirst)%3==1?41:0;
 if(id==Unison)return 3;
 if(id>=DetuneRouteFirst&&id<PreFourLfoCount)return 1;
 if(expandedDestination(id))return EstablishedDestinationCount;
 if(id>=24 && id<27) return 5;
 if(id>=27 && id<30) return 1;
 if(id>=34 && id<MatrixFirst) return extraSpecs[id-34].steps;
 if(id>=MatrixFirst && id<PreviousCount) return (id-MatrixFirst)%3==0 ? LegacySourceCount-1 : (id-MatrixFirst)%3==1 ? LegacyDestinationCount-1 : 0;
 return 0;
}
inline double extraDefault(int id) {
 // ARP: off; rate 1/16; gate 100 %; swing 50 %; chance 100 %; transpose 0; accent 50 %.
 if(id>=ArpFirst&&id<ArpEnd){constexpr double d[]={0,0,7./11,0,0,.99/1.99,0,1,0,0,0,.5,0,0,0,.5,0,0,0,1./(arp::chords::ShapeCount-1),0,0};return d[id-ArpFirst];}
 if(id>=LfoFeaturesFirst&&id<LfoFeaturesEnd)return (id-LfoFeaturesFirst)%5==2?.5:0.;
 if(id==DistOutput)return .5; // 0 dB trim; every other audit-appendix default is the legacy behavior (0).
 // MORPH: inert until a snapshot exists. Source Mod Wheel, depth +100 %, glide 5 ms, impulse 1/16.
 if(id>=MorphFirst&&id<MorphEnd){constexpr double d[]={0,1./13,1,0,0,0,.1,6./9,0,0};return d[id-MorphFirst];}
 if(id==DistDrive)return .5;
 if(id==DistMix||id==DistPlace)return 1;
 if(id==Eg2Rate)return 5./9;
 if(id==VcfBCutoff)return 1;
 if(id>=PreDualCount)return 0;
 if(id>=ExtraLfoFirst&&id<NewMatrixFirst){int base=lfoBase(id);return base>=34?extraSpecs[base-34].initial:0.;}
 if(id>=NewMatrixFirst&&id<NewDestinationFirst)return (id-NewMatrixFirst)%3==2?.5:0.;
 if(id>=34 && id<MatrixFirst) return extraSpecs[id-34].initial;
 return id>=MatrixFirst && id<PreviousCount && (id-MatrixFirst)%3==2 ? .5 : 0.;
}
inline int discrete(int id,double n) { return int(std::round(std::clamp(n,0.,1.)*stepsFor(id))); }
// The historical six-step parameter remains untouched. A live write to it
// releases the extension, including repeated automation values.
template<class S>inline int voiceChoice(const S&s){if(discrete(VoicesExtension,s[VoicesExtension]))return 5;return discrete(Voices,s[Voices]);}
template<class S>inline int voiceCount(const S&s){return VoiceChoices[voiceChoice(s)];}
inline void choiceText(const char *choices,int index,char *out,size_t size) {
 const char *p=choices;
 while(index-- && p && *p) { auto next=std::strchr(p,'|'); p=next?next+1:p+std::strlen(p); }
 if(!p) { if(size) out[0]=0; return; }
 auto end=std::strchr(p,'|'); auto n=std::min(size-1,end?size_t(end-p):std::strlen(p));
 std::memcpy(out,p,n); out[n]=0;
}
inline double divisionBeats(double n) {
 int k=int(std::round(n*29));
 return DivisionBeats[k/3]*(k%3==1?1.5:k%3==2?2./3:1.);
}
// Cutoff laws. x NOTE keeps the historical linear 0..50 multiplier of the
// (key-tracked) note; HZ is an even-octave 20 Hz..22 kHz taper (n=1 equals the
// historical maximum, 50 x 440 Hz). Both multiply the same 440 Hz-referenced tracking.
inline double cutoffHzLaw(double n){return 20*std::pow(1100.,std::clamp(n,0.,1.));}
inline double cutoffHzAtA4(double n,bool hzLaw){return hzLaw?cutoffHzLaw(n):440*(50*n);}
// Inverse used by the legacy-law knob: drag in octaves, store the historical linear value.
inline double legacyCutoffFromOctaves(double octaves){return std::clamp(std::exp2(octaves)/50.,0.,1.);}
inline void cutoffText(double hz,bool tracked,char*out,size_t size){
 if(hz>=1000)std::snprintf(out,size,"%.2f kHz%s",hz/1000,tracked?" @A4":"");else std::snprintf(out,size,"%.0f Hz%s",hz,tracked?" @A4":"");
}
inline double envelopeRangeScale(double n){return n>=.5?3.:1.;}
inline void extraText(int id,double n,char *out,size_t size) {
 if(id==MidiExpression){std::snprintf(out,size,"%.1f%%",n*100);return;}
 if((id>=ArpSourceFirst&&id<ArpFirst)||morphSourceExtension(id)){choiceText("Follow source|Arp Mod A|Arp Mod B",discrete(id,n),out,size);return;}
 if(id>=ArpFirst&&id<ArpEnd){int k=discrete(id,n);switch(id-ArpFirst){
  case 0:choiceText("OFF|ON|LATCH",k,out,size);return;
  case 1:choiceText(ArpOrderNames,k,out,size);return;
  case 2:choiceText(ArpRateNames,k,out,size);return;
  case 3:std::snprintf(out,size,"%d OCT",k+1);return;
  case 4:choiceText("UP|DOWN|UP-DOWN|ALTERNATE",k,out,size);return;
  case 5:std::snprintf(out,size,"%.0f%%",arpGate(n)*100);return;
  case 6:std::snprintf(out,size,"%.0f%%",arpSwing(n)*100);return;
  case 7:case 15:std::snprintf(out,size,"%.0f%%",n*100);return;
  case 8:choiceText("PATTERN|PLAYED|MIX",k,out,size);return;
  case 9:choiceText("KEY|BAR|SONG",k,out,size);return;
  case 10:choiceText("OFF|FILL",k,out,size);return;
  case 11:std::snprintf(out,size,"%+d st",k-24);return;
  case 12:choiceText("C|C#|D|D#|E|F|F#|G|G#|A|A#|B",k,out,size);return;
  case 13:choiceText(ArpScaleNames,k,out,size);return;
  case 14:choiceText("SEMITONES|DEGREES",k,out,size);return;
  case 17:if(k==0)std::snprintf(out,size,"OFF");else if(k<=arp::chords::Count)std::snprintf(out,size,"%s",arp::chords::Table[k-1].name);else std::snprintf(out,size,"USER %d",k-arp::chords::Count);return;
  case 18:choiceText("FIXED|SCALE",k,out,size);return;
  case 19:std::snprintf(out,size,"%s",arp::chords::Shapes[std::clamp(k,0,arp::chords::ShapeCount-1)].name);return;
  case 20:std::snprintf(out,size,"%s",arp::chords::VoicingNames[std::clamp(k,0,int(arp::chords::Voicing::Count)-1)]);return;
  case 21:std::snprintf(out,size,k?"INV %d":"ROOT",k);return;
  default:choiceText("A|B|C|D",k,out,size);return;}}
 if(id>=LfoFeaturesFirst&&id<LfoFeaturesEnd){int field=(id-LfoFeaturesFirst)%5;if(field<2)std::snprintf(out,size,"%.4fs",lfoTime(n,field));else if(field==2)std::snprintf(out,size,"%+.1f%%",(n*2-1)*100);else if(field==3)std::snprintf(out,size,"%.1f deg",n*360);else choiceText("Follow Phase|1x|2x|4x|8x",discrete(id,n),out,size);return;}
 if(id==DriveExtension){std::snprintf(out,size,"%.1f%%",n*100);return;}
 if(id>=MorphFirst&&id<MorphEnd){int k=discrete(id,n);switch(id-MorphFirst){
  case 0:std::snprintf(out,size,"%.1f%%",n*100);return;
  case 1:choiceText("OFF|Mod Wheel|Pressure|Pitch Bend|Expression|LFO 1|LFO 2|LFO 3|LFO 4|Velocity|Key|Note Random|EG1|EG2",k,out,size);return;
  case 2:std::snprintf(out,size,"%+.1f%%",(n*2-1)*100);return;
  case 3:choiceText("LINEAR|EXP|LOG|S-CURVE",k,out,size);return;
  case 4:choiceText("A > B|A > B > C|A > B > C > D|VECTOR XY",k,out,size);return;
  case 5:choiceText("HOLD A|AT 50%|AT NOTE-ON",k,out,size);return;
  case 6:std::snprintf(out,size,"%.1f ms",500*n*n);return;
  case 8:std::snprintf(out,size,"%.1f%%",n*100);return;
  case 9:choiceText("OFF|Mod Wheel|Pressure|Pitch Bend|Expression|LFO 1|LFO 2|LFO 3|LFO 4|Velocity|Key|Note Random|EG1|EG2",k,out,size);return;
  default:choiceText("4/1|2/1|1/1|1/2|1/4|1/8|1/16|1/32|1/64|1/128",k,out,size);return;}}
 if(id>=PreAuditCount){int k=discrete(id,n);
  if(id==CutoffLaw)choiceText("x NOTE|HZ",k,out,size);
  else if(id==VcfBFollow)choiceText("OFF|ENV+LFO|ENV+LFO",k,out,size);
  else if(id==DistLaw)choiceText("LEGACY|NEW",k,out,size);
  else if(id==DistQuality)choiceText("RAW|ADAA|ADAA+2X",k,out,size);
  else if(id==DistOutput)std::snprintf(out,size,"%+.1f dB",n*24-12);
  else if(id==Eg1Shape||id==Eg2Shape)choiceText("FOLLOW CURVE|SWELL|SMOOTH",k,out,size);
  else if(id==Eg1Range||id==Eg2Range)choiceText("x1|x3",k,out,size);
  else if(id==PitchLimit)choiceText("OFF|ON",k,out,size);
  else if(id>=LfoTargetFirst)choiceText("LFO1|LFO2|LFO3|LFO4",k,out,size);
  else choiceText("Follow destination|EG1 Sustain|EG2 Sustain",k,out,size);
  return;}
 if(id==VoicesExtension){choiceText("Follow voice count|32|32 (64 retired)",discrete(id,n),out,size);return;}
 if(id>=PreDistortionCount){if(id==DistMode)choiceText("OFF|SOFT CLIP|SINE FOLD|HARMONIC|RECTIFY DC|SUB|FEEDBACK FOLD|COMB|WRAP|RATE|SCULPT",discrete(id,n),out,size);else if(id==DistPlace)choiceText("PRE|POST",discrete(id,n),out,size);else std::snprintf(out,size,"%.1f%%",n*100);return;}
 if(id>=PreDualCount){int k=discrete(id,n);if(id==Eg2Sync)choiceText("FREE|RETRIG|FIT|LIMIT",k,out,size);else if(id==Eg2Rate)choiceText("4/1|2/1|1/1|1/2|1/4|1/8|1/16|1/32|1/64|1/128",k,out,size);else if(id==VcfRoute)choiceText("A ONLY|B ONLY|A>B|B>A|A+B",k,out,size);else if(id==VcfBType)choiceText("LP|HP|BP|NOTCH",k,out,size);else if(id==VcfBSlope)std::snprintf(out,size,"%d dB/oct",k?24:12);else if(id>=BFilterRouteFirst)choiceText("Follow destination|VCF B Cutoff|VCF B Resonance",k,out,size);else if(id==VcfBCutoff)std::snprintf(out,size,"%.0f Hz",n*22000);else std::snprintf(out,size,"%.1f%%",n*100);return;}
 if(id==Sustain||id==Sostenuto){std::snprintf(out,size,"%s",n>=.5?"ON":"OFF");return;}
 if(id==Width){std::snprintf(out,size,"%.0f%%",n*100);return;}
 int k=discrete(id,n);
 if(id>=RasterFirst){std::snprintf(out,size,"%s",k?"RASTER":"Follow engine");return;}
 if(id>=PositionRouteFirst){std::snprintf(out,size,"%s",k?Destinations[41+k]:"Follow destination");return;}
 if(id>=OscSourceFirst){int f=(id-OscSourceFirst)%6; if(f==0)choiceText("WAVE|ROM|USER",k,out,size);else if(f==4)choiceText("HOLD|LINEAR|BAND",k,out,size);else if(f==5)choiceText("STEP|MORPH",k,out,size);else if(f==3)std::snprintf(out,size,"%.1f%%",n*100);else std::snprintf(out,size,"%d",k);return;}
 if(id>=ExtraLfoFirst&&id<NewMatrixFirst){int base=lfoBase(id);if(base==4)std::snprintf(out,size,"%.2f Hz",.01*std::pow(10.,4*n));else if(base==5||base==6)std::snprintf(out,size,"%.0f%%",n*100);else if(base==26)choiceText("SINE|TRI|SAW UP|SAW DN|SQUARE|PULSE",k,out,size);else extraText(base,n,out,size);}
 else if(sourceExtension(id))std::snprintf(out,size,"%s",k?Sources[10+k]:"Follow source");
 else if(id>=NewMatrixFirst&&id<NewDestinationFirst){if((id-NewMatrixFirst)%3==0)std::snprintf(out,size,"%s",Sources[k]);else if((id-NewMatrixFirst)%3==1)std::snprintf(out,size,"%s",Destinations[k]);else std::snprintf(out,size,"%+.1f",(n*2-1)*100);}
 else if(id==Unison)choiceText("OFF|2|4|8",k,out,size);
 else if(id==Detune)std::snprintf(out,size,"%.1f ct",n*50);
 else if(id>=DetuneRouteFirst&&id<PreFourLfoCount)std::snprintf(out,size,"%s",k?"Unison Detune":"Follow destination");
 else if(expandedDestination(id)) {std::snprintf(out,size,"%s",k?Destinations[k-1]:"Follow legacy destination");}
 else if(id==Division) { int d=int(std::round(n*29)); std::snprintf(out,size,"%s%s",DivisionNames[d/3],d%3==1?"D":d%3==2?"T":""); }
 else if(id>=34 && id<MatrixFirst && extraSpecs[id-34].choices) choiceText(extraSpecs[id-34].choices,k,out,size);
 else if(id>=MatrixFirst && (id-MatrixFirst)%3==0) std::snprintf(out,size,"%s",Sources[k]);
 else if(id>=MatrixFirst && (id-MatrixFirst)%3==1) std::snprintf(out,size,"%s",Destinations[k]);
 else if(id>=MatrixFirst) std::snprintf(out,size,"%+.1f",(n*2-1)*100);
 else if(id==MasterTune) std::snprintf(out,size,"%+.1f ct",(n*2-1)*100);
 else std::snprintf(out,size,"%.3g",n);
}
} // namespace xs
