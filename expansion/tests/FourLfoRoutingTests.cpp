// GPL-2.0-or-later. Direct-depth isolation and all twelve matrix lanes.
#include "Core.h"
#include <iostream>
#include <stdexcept>
namespace xs {struct FourProbe {
 static auto&voice(Engine&e){return e.pool[0];}
 static auto values(Engine&e){return e.lfoValues;}
 static auto&groups(Engine&e){return e.groups;}
 static void converge(Engine&e){for(auto &v:e.pool)if(v.active){v.phase[0]=v.phase[1]=0;for(auto &phase:v.topologyPhase)phase={0,0};}}
 static auto&extra(Engine&e,int l){return e.extraLfos[l-1];}
 static float firstFactor(Engine&e){return e.lfoFactor;}
 static int destination(Engine&e){e.prepare();return e.routeCount==1?e.activeRoutes[0].destination:-1;}
};}
void check(bool value,const char*text){if(!value)throw std::runtime_error(text);}
int main(){try{using namespace xs;
 for(int slot=0;slot<12;++slot)for(int destination=0;destination<DestinationCount;++destination){Engine e;e.set(VoiceMode,1);e.set(matrixId(slot),1);e.set(matrixId(slot,2),.6);if(destination>=46)e.set(SustainRouteFirst+slot,(destination-45)/2.);else if(destination>=44)e.set(BFilterRouteFirst+slot,(destination-43)/2.);else if(destination>=42)e.set(PositionRouteFirst+slot,(destination-41)/2.);else if(slot<6){if(destination==41)e.set(DetuneRouteFirst+slot,1);else e.set(ExpandedDestinationFirst+slot,(destination+1)/41.);}else e.set(matrixId(slot,1),destination/41.);check(FourProbe::destination(e)==destination,"Destination inaccessible on matrix lane");e.note(60,true);for(int n=0;n<256;++n)check(std::isfinite(e.next()),"Destination render nonfinite");}
 for(double sr:{44100.,48000.,88200.,96000.})for(int clean:{0,1})for(int lfo=0;lfo<4;++lfo){Engine pitch,filter,flat;for(auto*e:{&pitch,&filter,&flat}){e->set(VoiceMode,1);e->set(Engine1,clean);e->set(Engine2,clean);e->set(21,.1);e->set(lfoParam(lfo,0),normalized(4,1.3));e->reset(sr);}pitch.set(lfoParam(lfo,1),.1);filter.set(lfoParam(lfo,2),.1);for(auto*e:{&pitch,&filter,&flat})e->note(60,true);double largestFilter=0;
  for(int n=0;n<int(sr/4);++n){auto &v=FourProbe::voice(pitch);float phase[2]={v.phase[0],v.phase[1]};pitch.next();filter.next();flat.next();auto values=FourProbe::values(pitch);float expected=v.hz*float(physical(0,pitch.state[0]))*std::max(0.f,1+values[lfo]*.1f)/float(sr);for(int o=0;o<2;++o){float delta=v.phase[o]-phase[o];if(delta<0)delta+=1;check(std::abs(delta-expected)<2e-6,"Direct pitch rate law or sample smoothness differs between VCOs");}largestFilter=std::max(largestFilter,double(std::abs(FourProbe::voice(filter).highG-FourProbe::voice(flat).highG)));}
  check(largestFilter>.001,"Dedicated filter depth did not reach cutoff");
 }
 Engine e;e.set(VoiceMode,1);for(int l=0;l<4;++l)e.set(lfoParam(l,0),.13*(l+1));int destinations[]={0,8,1,41};for(int slot=0;slot<12;++slot){e.set(matrixId(slot),.1);if(slot%4)e.set(SourceExtensionFirst+slot,(slot%4)/3.);e.set(matrixId(slot,2),.6);int destination=destinations[slot%4];if(destination>=46)e.set(SustainRouteFirst+slot,(destination-45)/2.);else if(destination>=44)e.set(BFilterRouteFirst+slot,(destination-43)/2.);else if(destination>=42)e.set(PositionRouteFirst+slot,(destination-41)/2.);else if(slot<6){if(destination==41)e.set(DetuneRouteFirst+slot,1);else e.set(ExpandedDestinationFirst+slot,(destination+1)/41.);}else e.set(matrixId(slot,1),destination/41.);}e.note(60,true);for(int n=0;n<4096;++n){e.next();auto values=FourProbe::values(e);for(int l=0;l<4;++l)check(std::abs(FourProbe::voice(e).mod[destinations[l]]-values[l]*.6f)<2e-6,"LFO source alias or non-sample-clock summing");}
 for(double sr:{44100.,48000.,88200.,96000.})for(int count=1;count<=3;++count)for(int wave=0;wave<6;++wave){Engine group;group.set(VoiceMode,1);group.set(Unison,count/3.);group.set(24,wave/5.);group.set(25,wave/5.);group.set(7,.5);group.set(21,.1);group.set(Detune,.5);group.reset(sr);group.note(60,true);for(int n=0;n<10000;++n){if(n==4096||n==6000)FourProbe::converge(group);group.next();if(n>2048)for(auto &g:FourProbe::groups(group))if(g.active)check(std::isfinite(g.last),"Static group became nonfinite under forced convergence");}}
 // LFO targets: Rate/Phase/Polarity routes reach LFO2..4 without touching the global LFO1.
 for(int slot=0;slot<12;++slot)for(int lfo=1;lfo<4;++lfo)for(int field=0;field<3;++field){
  Engine e;e.set(VoiceMode,1);int base=field==0?10:field==1?26:27;
  e.set(matrixId(slot),1.);e.set(matrixId(slot,2),field==1?.75:1.);
  if(slot<6){if(base<LegacyDestinationCount)e.set(matrixId(slot,1),base/double(LegacyDestinationCount-1));else e.set(ExpandedDestinationFirst+slot,(base+1)/double(EstablishedDestinationCount));}
  else e.set(matrixId(slot,1),base/41.);
  e.set(LfoTargetFirst+slot,lfo/3.);
  check(routeDestination(e.state,slot)==DestinationCount+(lfo-1)*3+field,"LFO target did not decode");
  check(lfoTargetBase(routeDestination(e.state,slot))==base&&lfoTargetIndex(routeDestination(e.state,slot))==lfo,"LFO target helpers disagree");
  e.reset(48000);e.note(60,true);for(int n=0;n<64;++n)e.next();
  for(int other=1;other<4;++other){auto&x=FourProbe::extra(e,other);bool hit=other==lfo;
   if(field==0)check(std::abs(x.lfoFactor-(hit?16.f:1.f))<1e-4,"LFO target rate factor wrong");
   if(field==1)check(x.effectivePhase==(hit?1:0),"LFO target phase choice wrong");
   if(field==2)check(x.effectivePolarity==(hit?1:0),"LFO target polarity choice wrong");}
  check(FourProbe::firstFactor(e)==1.f,"LFO target leaked into the global LFO1");
  e.note(60,false);for(int n=0;n<48000;++n)e.next();
 }
 std::cout<<"PASS LFO2-4 Rate/Phase/Polarity targets on all 12 lanes, isolated from LFO1 and each other\n";
 std::cout<<"PASS all 46 destinations on all 12 lanes; 4 isolated direct pitch/filter depths at 4 rates in CLASSIC/CLEAN; exact simultaneous four-source summing; finite static 2/4/8 output under forced convergence at all rates (intentional crest reinforcement retained)\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
