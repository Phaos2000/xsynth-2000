// GPL-2.0-or-later. Whole-chord live topology/state and bounded RT regression.
#define XSYNTH_STEAL_LAB
#include "VoiceStealTests.cpp"
namespace xs {struct DspValidationProbe {
 static void prepare(Engine&e){e.prepare();}
 static auto&voices(Engine&e){return e.pool;}
 static auto&old(Engine&e){return e.topologyVoices;}
 static int remaining(const Engine&e){return e.topologyTailRemaining;}
 static int count(const Engine&e){return e.groupSize;}
 static unsigned extra(const Engine&e){return e.topologyExtraRenders;}
 static int tails(const Engine&e){int n=0;if(e.topologyTailRemaining)for(const auto&v:e.topologyVoices)n+=v.active;return n;}
 static int groups(const Engine&e){int n=0;for(auto&g:e.groups)n+=g.active;return n;}
};}
int main(){try{using namespace xs;
 for(double rate:{44100.,48000.,96000.})for(int from=0;from<4;++from)for(int to=0;to<4;++to)if(from!=to)for(int notes:{1,4,6}){
  auto e=std::make_unique<Engine>();setup(*e,from,5,rate);e->set(9,.85);e->set(10,.85);e->set(12,.9);
  for(int i=0;i<notes;++i)e->note(48+i*3,true,.7f,100+i);for(int n=0;n<8000;++n)e->next();
  auto before=std::make_unique<Engine>(*e);e->set(Unison,to/3.);DspValidationProbe::prepare(*e);
  for(const auto&v:DspValidationProbe::voices(*e))if(v.active){bool found=false;for(const auto&old:DspValidationProbe::voices(*before))if(old.active&&old.noteId==v.noteId){require(v.eg[0].value==old.eg[0].value&&v.eg[0].stage==old.eg[0].stage&&v.eg[0].progress==old.eg[0].progress,"live Unison restarted envelope");require(v.velocity==old.velocity&&v.keyDown==old.keyDown&&v.pedalLatched==old.pedalLatched,"live Unison lost note metadata");found=true;break;}if(notes<=4)require(found,"capacity-preserving transition invented a note");}
  before->next();e->next();require(std::abs(e->outputLeft()-before->outputLeft())<3.e-6&&std::abs(e->outputRight()-before->outputRight())<3.e-6,"outgoing first sample not real old waveform");
  require(DspValidationProbe::tails(*e)<=32&&e->activeVoices()<=32,"topology storage bound");
  if(notes<=4)require(e->activeVoices()+DspValidationProbe::extra(*e)<=32,"retained members were rendered twice");
  for(int n=0;n<int(rate*.003);++n){e->next();if(notes<=4)require(e->activeVoices()+DspValidationProbe::extra(*e)<=32,"held chord transition exceeded32 voice renders");}require(!DspValidationProbe::remaining(*e),"topology tail not reclaimed");
  require(e->activeVoices()<=32,"primary count overflow");if(to==3&&notes==6)require(DspValidationProbe::groups(*e)==4,"six-note capacity reduction changed");
  for(int i=0;i<notes;++i)e->note(48+i*3,false,0,100+i);for(auto&v:DspValidationProbe::voices(*e))require(!v.active||!v.gate,"live topology broke note-off IDs");
 }
 // Sustain, sostenuto and release trajectories remain live through count edits.
 for(int pedal:{Sustain,Sostenuto}){auto e=std::make_unique<Engine>();setup(*e,0,5);e->note(60,true,.6f,77);for(int n=0;n<2000;++n)e->next();e->set(pedal,1);e->note(60,false,0,77);for(int u:{1,2,3,0,3}){e->set(Unison,u/3.);for(int n=0;n<128;++n)e->next();bool gate=false;for(auto&v:DspValidationProbe::voices(*e))if(v.active){gate|=v.gate;require(v.noteId==77&&!v.keyDown,"pedal identity changed");}require(gate,"pedal hold lost during topology edit");}e->set(pedal,0);for(auto&v:DspValidationProbe::voices(*e))require(!v.active||!v.gate,"pedal release stuck after topology edit");}
 // A count edit during release must not restart/erase the tail.
 for(int mode:{0,1,2}){auto e=std::make_unique<Engine>();setup(*e,2,5);e->set(VoiceMode,mode/2.);e->set(12,.95);e->note(60,true,.7,5);for(int n=0;n<2048;++n)e->next();e->note(60,false,0,5);e->set(Unison,1);e->next();require(e->activeVoices()==8,"released group discarded by count edit");for(auto&v:DspValidationProbe::voices(*e))if(v.active)require(!v.gate&&v.eg[0].stage==2,"release stage restarted");}
 // A topology edit during an existing whole-chord handoff continues its
 // waveform and its in-progress blend, rather than discarding either state.
 {auto e=std::make_unique<Engine>();setup(*e,3,5);for(int k=0;k<4;++k)e->note(48+k*3,true,.7,k);for(int n=0;n<1000;++n)e->next();for(int k=0;k<4;++k)e->note(60+k*3,true,.7,10+k);auto reference=std::make_unique<Engine>(*e);e->set(Unison,2./3);e->next();reference->next();require(std::abs(e->outputLeft()-reference->outputLeft())<3.e-6&&std::abs(e->outputRight()-reference->outputRight())<3.e-6,"count edit discarded active chord handoff");}
 // A steal in the same sample as a count edit belongs to the incoming side
 // of that edit; adding it at full gain would double the outgoing signal.
 {auto e=std::make_unique<Engine>();setup(*e,2,3);e->note(48,true,.7,1);e->note(52,true,.7,2);for(int n=0;n<2000;++n)e->next();auto reference=std::make_unique<Engine>(*e);e->set(Unison,1);e->note(60,true,.7,3);e->next();reference->next();require(std::abs(e->outputLeft()-reference->outputLeft())<3.e-6&&std::abs(e->outputRight()-reference->outputRight())<3.e-6,"same-sample count/steal doubled outgoing gain");}
 // Rapid automation queues the most recent topology; no audible tail eviction.
 {auto e=std::make_unique<Engine>();setup(*e,0,5);for(int k=0;k<4;++k)e->note(48+3*k,true,.7,k);for(int n=0;n<500;++n)e->next();allocations=deallocations=0;allocationWatch=true;
  for(int n=0;n<12000;++n){if(n%7==0)e->set(Unison,((n/7)%4)/3.);if(n%29==0)e->note(60+(n/29)%12,true,.7,1000+n/29);if(n%31==0)e->note(60+(n/31)%12,false,0,1000+n/31);e->next();require(e->activeVoices()<=32&&DspValidationProbe::tails(*e)<=32&&StealProbe::tails(*e)<=16,"rapid edit voice bound");require(std::isfinite(e->outputLeft())&&std::isfinite(e->outputRight()),"rapid edit nonfinite");}
  e->set(Unison,1);for(int n=0;n<256;++n)e->next();allocationWatch=false;require(!allocations&&!deallocations,"live topology allocated/freed on audio thread");require(DspValidationProbe::count(*e)==8&&!DspValidationProbe::remaining(*e),"latest topology request not applied");e->allOff();for(auto&v:DspValidationProbe::voices(*e))require(!v.active||!v.gate,"panic left gate");
 }
 static_assert(Width==173&&Sustain==174&&Sostenuto==175&&PreDualCount==176&&PreDistortionCount==196&&PreVoicesCount==200&&PreAuditCount==201&&PreMorphCount==235,"parameter identity changed");
 std::cout<<"PASS108 count-transition cases:3rates/12ordered changes/1-4-6notes; real outgoing waveform; retained ADSR/note IDs; pedals/release; bounded allocation-free rapid edits. Engine="<<sizeof(Engine)<<" bytes\n";return 0;
 }catch(const std::exception&e){allocationWatch=false;std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
