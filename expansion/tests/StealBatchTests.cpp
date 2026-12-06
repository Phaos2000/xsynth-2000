// GPL-2.0-or-later. Chord-batch saturation must never truncate an already audible tail.
#define XSYNTH_STEAL_LAB
#include "VoiceStealTests.cpp"
int main(){try{using namespace xs;
 for(double rate:{44100.,48000.,96000.})for(int u=0;u<4;++u)for(double width:{0.,1.}){
  auto current=std::make_unique<Engine>();auto&e=*current;setup(e,u,u+2,rate);e.set(Width,width);e.set(Detune,.6);StealProbe::configure(e,4,2);for(int k=0;k<4;++k)e.note(48+k*3,true,.7,k);for(int n=0;n<4096;++n)e.next();auto baseline=std::make_unique<Engine>(e);StealProbe::configure(*baseline,4,0);
  for(int chord=0;chord<4;++chord){for(int k=0;k<4;++k){int pitch=48+(chord%2)*2+k*3,id=100+chord*4+k;e.note(pitch,true,.7,id);baseline->note(pitch,true,.7,id);}require(StealProbe::tails(e)==0,"saturated chord was only partially retired");for(int n=0;n<512;++n){e.next();baseline->next();require(StealProbe::left(e)==StealProbe::left(*baseline)&&StealProbe::right(e)==StealProbe::right(*baseline),"whole-batch fallback differs from baseline");}}
  // A single replacement still uses a full outgoing trajectory.
  auto uninterrupted=std::make_unique<Engine>(e);e.note(72,true,.7,500);require(StealProbe::tails(e)==UnisonCounts[u],"single steal lost retirement");e.next();uninterrupted->next();require(std::abs(StealProbe::left(e)-StealProbe::left(*uninterrupted))<1.e-6,"single steal trajectory discontinuity");
  e.note(74,true,.7,501);e.next();require(StealProbe::tails(e)==2*UnisonCounts[u],"two-tail capacity wrong");auto oldPhase=StealProbe::retire(e)[0].voices[0].phase[0];int oldRemaining=StealProbe::retire(e)[0].remaining;for(int k=0;k<4;++k)e.note(60+k,true,.7,600+k);require(StealProbe::retire(e)[0].remaining==oldRemaining,"saturation replaced audible tail");e.next();require(StealProbe::retire(e)[0].remaining==oldRemaining-1&&StealProbe::retire(e)[0].voices[0].phase[0]!=oldPhase,"audible tail stopped advancing on overflow");
 }
 std::cout<<"PASS24 rate/count/width cases; repeated4-note saturated batches exactly match baseline in both channels; normal single/two-note trajectories continue; already audible tails never evicted.\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
