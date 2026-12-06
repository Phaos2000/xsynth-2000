// GPL-2.0-or-later. Behavioral LFO motion, compatibility and realtime regressions.
#include "Core.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdlib>
static bool watchAlloc=false;static size_t audioAllocations=0;
void* operator new(size_t n){if(watchAlloc)++audioAllocations;if(auto*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}void operator delete(void*p,size_t)noexcept{std::free(p);}
static size_t checks=0;
static void check(bool ok,const char*msg){++checks;if(!ok)throw std::runtime_error(msg);}
static double timeN(double seconds,int field=0){return std::log1p(seconds*1000)/std::log(field?10001.:5001.);}
namespace xs { struct LfoFeatureProbe {
static std::unique_ptr<xs::Engine> engine(double sr=48000){auto e=std::make_unique<xs::Engine>();e->state=xs::defaults();e->reset(sr);e->prepare();return e;}
static float sample(Engine&e,int l=0){if(e.changed)e.prepare();return e.lfo(l);}
static int run(int argc,char**argv){try{using namespace xs;
 check(LfoFeaturesFirst==246&&LfoFeaturesEnd==266,"Stable append-only parameter space");
 auto s=defaults();for(int l=0;l<4;++l)for(int f=0;f<5;++f)check(s[lfoFeature(l,f)]==(f==2?.5:0.),"Legacy defaults");
 auto legacy=encode(s);check(documentState::u32(legacy.data()+16)==Count,"Default saves store the full parameter count");State recalled;check(decode(legacy.data(),legacy.size(),recalled)&&recalled==s,"Old default state recall");
 for(int l=0;l<4;++l)for(int f=0;f<5;++f)for(double value:{0.,.137159265358979,.5,1.}){auto state=s;state[lfoFeature(l,f)]=value;auto bytes=encode(state);State roundtrip;check(decode(bytes.data(),bytes.size(),roundtrip)&&roundtrip==state,"New/hidden parameter roundtrip changed a value");}
 if(argc==2){std::ifstream in(argv[1],std::ios::binary);std::vector<uint8_t>b{std::istreambuf_iterator<char>(in),{}};State old;check(decode(b.data(),b.size(),old),"Supplied old CPU patch recall");for(int l=0;l<4;++l)for(int f=0;f<5;++f)check(old[lfoFeature(l,f)]==(f==2?.5:0.),"Old patch appended defaults");}
 // Default bypass is literal; FREE ignores the stored restart offset.
 for(int shape=0;shape<8;++shape){auto a=engine(),b=engine();for(int l=0;l<4;++l){for(auto*e:{a.get(),b.get()}){e->set(lfoParam(l,3),std::min(shape,5)/5.);e->set(lfoParam(l,7),shape<6?0.:(shape-5)/2.);}b->set(lfoFeature(l,3),.37123);}
  for(int i=0;i<4000;++i){if(i==100||i==700){a->note(60,true);b->note(60,true);}for(int l=0;l<4;++l)check(sample(*a,l)==sample(*b,l),"FREE/zero-envelope/neutral-skew bypass changed output");}
 }
 // An irrelevant stored phase must not force the legacy engine onto a different DSP path.
 for(double phase:{0.,1.}){auto a=engine(),b=engine();a->set(LfoPhase,phase);b->set(LfoPhase,phase);a->set(5,.1);b->set(5,.1);b->set(lfoFeature(0,3),.37123);a->note(60,true);b->note(60,true);for(int i=0;i<12000;++i)check(a->next()==b->next(),"Inactive Start Phase changed full-engine audio");}
 // Delay/fade gates output, never the phase clock, across sample rates and all four LFOs.
 for(double sr:{44100.,48000.,96000.}){auto a=engine(sr),b=engine(sr);for(int l=0;l<4;++l){b->set(lfoFeature(l,0),timeN(.01));b->set(lfoFeature(l,1),timeN(.02,1));}a->note(60,true);b->note(60,true);int delay=int(std::round(sr*.01)),fade=int(std::round(sr*.02));
  for(int i=0;i<delay+fade+4;++i)for(int l=0;l<4;++l){float raw=sample(*a,l),actual=sample(*b,l),gain=i<delay?0:float(std::clamp(double(i-delay)/fade,0.,1.));check(actual==raw*gain,"Delay/fade timing or full-depth contribution");check((l?a->extraLfos[l-1].lfoPhaseAccumulator:a->lfoPhaseAccumulator)==(l?b->extraLfos[l-1].lfoPhaseAccumulator:b->lfoPhaseAccumulator),"Delay/fade suspended phase clock");}
  b->note(62,true);check(sample(*b,0)==0&&b->lfoMotionState[0].age==1,"Repeated note did not restart output envelope");b->note(62,false);sample(*b,0);check(b->lfoMotionState[0].age==2,"Release reset/truncated output-envelope clock");
 }
 // Mono note-off can retarget an already held key: KEY/finite retriggers must
 // restart the onset envelope too, while FREE preserves its elapsed envelope.
 for(bool retrig:{false,true}){auto e=engine();for(int l=0;l<4;++l){e->set(lfoParam(l,5),retrig?.5:0.);e->set(lfoFeature(l,0),timeN(.01));}e->note(60,true);for(int i=0;i<600;++i)for(int l=0;l<4;++l)sample(*e,l);e->note(64,true);for(int i=0;i<100;++i)for(int l=0;l<4;++l)sample(*e,l);e->note(64,false);for(int l=0;l<4;++l)check(e->lfoMotionState[l].age==(retrig?0:100),"Mono held-key retarget onset/restart behavior");}
 // Beat-clock onset envelopes use accumulated musical time, including tempo changes.
 auto ratio=[](double beats){for(int k=0;k<=30;++k)if(std::abs(lfoTimeBeats(k/30.)-beats)<1.e-12)return k/30.;throw std::runtime_error("Ratio fixture");};
 check(lfoTime(1,0)>4.999999&&lfoTime(1,0)<5.000001&&lfoTime(1,1)>9.999999&&lfoTime(1,1)<10.000001,"Free-time ranges");
 double lastRatio=-1;for(int k=0;k<=30;++k){double beats=lfoTimeBeats(k/30.);check(beats>lastRatio,"Tempo ratios not ordered");lastRatio=beats;char text[32]{};lfoTimeRatioText(k/30.,text,sizeof text);check(*text!=0,"Ratio text missing");}
 for(double sr:{44100.,48000.,96000.})for(double bpm:{60.,120.,180.}){auto e=engine(sr);e->transport(bpm,true,0,true,true);e->set(LfoClock,1);e->set(lfoFeature(0,0),ratio(1));e->set(lfoFeature(0,1),ratio(2));e->note(60,true);int delay=int(std::round(sr*60/bpm)),fade=int(std::round(sr*120/bpm));
  for(int i=0;i<delay+fade+3;++i){float value=sample(*e);if(i<delay-1)check(value==0,"Tempo-synced delay fired early");if(i==delay+fade+2)check(lfoMotion::gain(e->lfoSettings[0],e->lfoMotionState[0])==1,"Tempo-synced fade did not reach full depth");}check(std::abs(e->lfoMotionState[0].beatAge-(delay+fade+3)*bpm/(60*sr))<1.e-9,"Beat clock/sample-rate drift");}
 {auto e=engine();e->transport(120,true,0,true,true);e->set(LfoClock,1);e->set(lfoFeature(0,0),ratio(1));e->note(60,true);for(int i=0;i<12000;++i)check(sample(*e)==0,"Initial half-beat delay");double age=e->lfoMotionState[0].beatAge;e->transport(60,true,.5,true,true);check(e->lfoMotionState[0].beatAge==age,"Tempo change reset elapsed musical time");for(int i=0;i<23998;++i)check(sample(*e)==0,"Slower tempo consumed delay too soon");for(int i=0;i<5;++i)sample(*e);check(lfoMotion::gain(e->lfoSettings[0],e->lfoMotionState[0])==1,"Remaining half beat did not follow slower tempo");
  e->set(LfoPhase,1);e->note(62,true);e->transport(60,true,.5,true,false);age=e->lfoMotionState[0].beatAge;for(int i=0;i<100;++i)sample(*e);check(e->lfoMotionState[0].beatAge==age,"HOST-paused beat envelope advanced");}
 for(int i=0;i<=10000;++i){float p=i/10000.f;check(lfoMotion::warp(p,.5)==p,"Neutral skew not exact identity");for(double skew:{0.,.001,.3,.7,.999,1.}){float q=lfoMotion::warp(p,skew);check(std::isfinite(q)&&q>=0&&q<=1,"Skew endpoint escaped cycle bounds");if(i)check(q>=lfoMotion::warp((i-1)/10000.f,skew),"Skew reversed time within a cycle");}}
 for(double skew:{0.,.1,.9,1.}){float breakpoint=float(.02+.96*skew);check(std::abs(lfoMotion::warp(breakpoint,skew)-.5f)<1.e-6,"Skew did not move temporal midpoint");}
 for(int shape=0;shape<8;++shape){auto a=engine(),b=engine(),c=engine();for(auto*e:{a.get(),b.get(),c.get()}){e->set(4,1);e->set(26,std::min(shape,5)/5.);e->set(LfoRandom,shape<6?0.:(shape-5)/2.);}b->set(lfoFeature(0,2),.91);c->set(lfoFeature(0,2),.91);
  for(int n=0;n<12000;++n){float old=sample(*a),warped=sample(*b);check(warped==sample(*c)&&std::isfinite(warped)&&std::abs(warped)<=1,"Skew random/discrete shape determinism/bounds");check(a->lfoPhaseAccumulator==b->lfoPhaseAccumulator,"Skew changed nominal Rate/period");if(shape==6)check(old==warped,"S&H deliberately preserves its one-state-per-cycle timing");}
 }
 for(int l=0;l<4;++l)for(double start:{0.,.25,.37123,.9999,1.}){auto e=engine();e->set(lfoParam(l,5),.5);e->set(lfoFeature(l,3),start);e->note(60,true);sample(*e,l);double phase=l?e->extraLfos[l-1].lfoPhaseAccumulator:e->lfoPhaseAccumulator;check(std::abs(phase-((start==1?0:start)+double(l?e->extraLfoRates[l-1]:e->p[4])/e->sr))<1.e-12,"Restart phase accuracy (existing advance-before-read convention)");check(e->state[lfoFeature(l,3)]==start,"Start phase value erased");}
 // Finite modes share a global restart, emit N cycles, then stop at zero.
 for(double sr:{44100.,48000.})for(int l=0;l<4;++l)for(int mode=1;mode<=4;++mode){auto e=engine(sr);e->set(lfoParam(l,0),1);e->set(lfoFeature(l,4),mode/4.);e->note(60,true);int frames=int(sr/10)*(1<<(mode-1));for(int i=0;i<frames;++i)check(std::isfinite(sample(*e,l)),"Finite burst nonfinite");double phase=l?e->extraLfos[l-1].lfoPhaseAccumulator:e->lfoPhaseAccumulator;for(int i=0;i<10;++i)check(sample(*e,l)==0,"Finite burst failed to stop at zero");check(phase==(l?e->extraLfos[l-1].lfoPhaseAccumulator:e->lfoPhaseAccumulator),"Finite clock continued after completion");e->note(62,true);check(e->lfoMotionState[l].travel==0&&e->lfoMotionState[l].fired,"Repeated note did not restart finite burst");sample(*e,l);check(e->lfoMotionState[l].travel>0,"Retriggered finite burst did not run");e->set(lfoParam(l,5),0);check(e->state[lfoFeature(l,4)]==0,"Old Phase automation did not take over finite extension");}
 for(int unison:{0,3}){auto e=engine();e->set(VoiceMode,1);e->set(Voices,1);e->set(Unison,unison/3.);for(int l=0;l<4;++l){e->set(lfoParam(l,1),.05);e->set(lfoFeature(l,0),timeN(.01));e->set(lfoFeature(l,1),timeN(.02,1));e->set(lfoFeature(l,2),.8);e->set(lfoFeature(l,3),.25);e->set(lfoFeature(l,4),.5);}e->note(60,true);for(int i=0;i<256;++i)e->next();size_t before=audioAllocations;watchAlloc=true;bool safe=true;
  for(int i=0;i<12000;++i){if(i%1000==0)e->note(48+(i/1000)%12,true);if(i%1000==700)e->note(48+(i/1000)%12,false);if(i%64==0)e->set(lfoFeature(0,2),.2+.6*(i%1024)/1024.);float x=e->next();safe&=std::isfinite(x);}
  watchAlloc=false;check(safe&&e->numericalFaults==0,"Polyphony/steal/release/unison finite motion failed");check(before==audioAllocations,"Realtime note/render/automation allocated memory");check(e->lfoMotionState.size()==4,"LFO clocks expanded per unison member");
 }
 // Dense moving controls must retain coherent U8 sharing and packed/scalar parity.
 uint64_t sharedFrames=0,packedFrames=0;
 for(int mode=0;mode<6;++mode){auto packed=engine(),scalar=engine();for(auto*e:{packed.get(),scalar.get()}){e->set(VoiceMode,1);e->set(Voices,1);e->set(Unison,1);e->set(Detune,.3);e->transport(120,true,0,true,true);for(int l=0;l<4;++l){e->set(lfoParam(l,1),.03);if(mode==1||mode==5){e->set(lfoFeature(l,0),timeN(.01));e->set(lfoFeature(l,1),timeN(.02,1));}if(mode==2)e->set(lfoFeature(l,2),.8);if(mode==3)e->set(lfoParam(l,5),.5);if(mode==4)e->set(lfoFeature(l,4),.25);if(mode==5)e->set(lfoParam(l,4),1);}for(int n:{48,55,60,64})e->note(n,true);}
  uint64_t shared=0,ready=0;for(int i=0;i<8000;++i){if(mode==2)for(int l=0;l<4;++l){double value=.5+.45*std::sin(i*.001);packed->set(lfoFeature(l,2),value);scalar->set(lfoFeature(l,2),value);}float a=packed->next(),b=scalar->nextScalar();check(a==b&&packed->outputLeft()==scalar->outputLeft()&&packed->outputRight()==scalar->outputRight(),"New LFO controls broke packed/scalar exact parity");for(int g=0;g<4;++g){shared+=packed->groups[g].noteShared;ready+=packed->groups[g].noteShared&&!packed->sharedWaveControls&&packed->fullBatchReady(g*8,packed->pool[g*8]);}}
  check(shared>1000&&ready>1000,"LFO feature disabled coherent sharing or packed eligibility");sharedFrames+=shared;packedFrames+=ready;
 }
 std::cout<<"PASS "<<sharedFrames<<" coherent shared-group frames,"<<packedFrames<<" full packed eligibility frames;48,000 exact packed/scalar stereo frames across6 feature conditions,including every-sample4-LFO Skew automation\n";
 std::cout<<"PASS "<<checks<<" LFO feature checks: old/default state, independent/hidden parameters, exact neutral/FREE bypass, delay/fade sample timing at3 rates, all8 shapes, phase,1/2/4/8 cycles, retrigger/release, U1/U8/polyphony/stealing; zero realtime allocations\n";return 0;
}catch(const std::exception&e){watchAlloc=false;std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}

}; }
int main(int argc,char**argv){return xs::LfoFeatureProbe::run(argc,argv);}
