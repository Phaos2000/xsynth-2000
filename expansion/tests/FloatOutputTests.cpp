// GPL-2.0-or-later. Approved finite floating-point output, source and VST3 ABI.
#define main unused_performance_entry
#include "ProductionHostPerformance.cpp"
#undef main
#include <memory>
#include <limits>
namespace xs {struct DspValidationProbe {
 static float raw(const Engine&e){return e.preLimiterOutput;}
 static float left(const Engine&e){return e.preOutputLeft;}
 static float right(const Engine&e){return e.preOutputRight;}
 static unsigned faults(const Engine&e){return e.numericalFaults;}
 static float inject(Engine&e,float mono,float left,float right){e.preLimiterOutput=mono;e.preOutputLeft=left;e.preOutputRight=right;return e.finishOutput();}
};}
std::vector<double> hostAudio(Module&m,const xs::State&s,int block,bool wideSamples){
 Runtime r(m);ProcessSetup setup{};setup.processMode=kRealtime;setup.symbolicSampleSize=wideSamples?kSample64:kSample32;setup.maxSamplesPerBlock=1024;setup.sampleRate=48000;
 require(r.processor->setupProcessing(setup)==kResultOk,"float ABI setup");auto bytes=xs::encode(s);MemoryStream stream(bytes.data(),bytes.size());require(r.component->setState(&stream)==kResultOk,"float ABI state");
 r.component->activateBus(kAudio,kOutput,0,true);r.component->activateBus(kEvent,kInput,0,true);require(r.component->setActive(true)==kResultOk,"float ABI active");require(r.processor->setProcessing(true)==kResultOk,"float ABI processing");
 std::array<double,1024>left{},right{};double*channels[]={left.data(),right.data()};if(wideSamples)r.bus.channelBuffers64=channels;r.data.symbolicSampleSize=setup.symbolicSampleSize;
 std::vector<double>audio;audio.reserve(96000*2);
 for(int n=0;n<96000;n+=block){EventList notes;if(n==0)for(int pitch:{48,52,55,59}){Event e{};e.type=Event::kNoteOnEvent;e.noteOn.pitch=pitch;e.noteOn.noteId=pitch;e.noteOn.velocity=.7f;notes.addEvent(e);}r.data.inputEvents=&notes;r.data.numSamples=std::min(block,96000-n);require(r.processor->process(r.data)==kResultOk,"float ABI process");for(int i=0;i<r.data.numSamples;++i){double l=wideSamples?left[i]:r.left[i],rr=wideSamples?right[i]:r.right[i];require(std::isfinite(l)&&std::isfinite(rr),"nonfinite host output");audio.push_back(l);audio.push_back(rr);}}
 return audio;
}
int main(int argc,char**argv){try{
 require(argc==3,"DLL and exact preset required");using namespace xs;
 static_assert(Width==173&&Sustain==174&&Sostenuto==175&&PreDualCount==176&&PreDistortionCount==196&&PreVoicesCount==200&&PreAuditCount==201&&PreMorphCount==235,"parameter identity changed");
 std::ifstream f(argv[2],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(f),{}};State saved;table::Document d;require(decodeDocument(bytes.data(),bytes.size(),saved,d),"float fixture decode");auto encoded=encodeDocument(saved,d);State roundtrip;table::Document again;require(decodeDocument(encoded.data(),encoded.size(),roundtrip,again)&&roundtrip==saved,"state semantics changed");
 size_t overs=0,frames=0;
 for(double rate:{44100.,48000.,96000.})for(int u=0;u<4;++u)for(double width:{0.,1.}){
  auto e=std::make_unique<Engine>();e->setAssets(&table::factoryBank());e->state=saved;e->state[Unison]=u/3.;e->state[Width]=width;e->state[23]=1;e->reset(rate);e->transport(125,true,0,true);for(int pitch:{48,52,55,59})e->note(pitch,true,.7f,pitch);
  for(int n=0;n<12000;++n){float mono=e->next(),l=e->outputLeft(),r=e->outputRight();require(std::isfinite(mono)&&std::isfinite(l)&&std::isfinite(r),"nonfinite float source");require(mono==DspValidationProbe::raw(*e)&&l==DspValidationProbe::left(*e)&&r==DspValidationProbe::right(*e),"finite source output transformed");overs+=std::abs(l)>1;overs+=std::abs(r)>1;++frames;}
  require(!DspValidationProbe::faults(*e),"source numerical fault");e->set(29,0);for(int n=0;n<256;++n)require(e->next()==0&&e->outputLeft()==0&&e->outputRight()==0,"POWER gate changed");
 }
 require(overs>1000,"no real above-unity source coverage");
 {auto e=std::make_unique<Engine>();LegacyEngine legacy;auto s=defaults();s[23]=1;s[11]=1;s[7]=0;s[21]=1;s[24]=.8;e->state=legacy.state=s;e->reset(48000);legacy.reset(48000);e->note(60,true);legacy.note(60,true);require(e->usingLegacy(),"legacy fallback not covered");const float dcPole=float(std::exp(-2*3.14159265358979*5/48000.));float dcX=0,dcY=0;size_t high=0;for(int n=0;n<48000;++n){float a=e->next(),b=legacy.next(),x=legacy.lastOutputBeforeClamp,y=x-dcX+dcPole*dcY;dcX=x;if(x==0&&std::abs(y)<1e-7f)y=0;dcY=y;require(a==DspValidationProbe::raw(*e)&&std::clamp(x,-1.f,1.f)==b&&a==y,"fallback DSP changed beyond output clamp and 5 Hz output DC blocker");high+=std::abs(a)>1;}require(high>0,"fallback above-unity coverage missing");}
 {auto e=std::make_unique<Engine>();float maximum=std::numeric_limits<float>::max();require(DspValidationProbe::inject(*e,maximum,-maximum,2)==maximum&&e->outputLeft()==-maximum&&e->outputRight()==2,"finite peaks limited");require(!DspValidationProbe::faults(*e),"finite peak reported as fault");for(float fault:{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN()}){require(DspValidationProbe::inject(*e,0,fault,0)==0&&e->outputLeft()==0&&e->outputRight()==0,"nonfinite fault escaped");}require(DspValidationProbe::faults(*e)==2,"numerical fault accounting");require(DspValidationProbe::inject(*e,2,-3,4)==2,"fault guard latched normal audio");}
 Module module(argv[1]);size_t hostOvers=0;
 for(double width:{0.,1.}){auto s=saved;s[Unison]=1;s[Width]=width;s[23]=1;std::vector<double>reference;for(bool wideSamples:{false,true})for(int block:{64,128,256}){auto audio=hostAudio(module,s,block,wideSamples);if(reference.empty())reference=audio;require(audio==reference,"floating host sample size/block parity");for(double x:audio)hostOvers+=std::abs(x)>1;}s[29]=0;auto silent=hostAudio(module,s,128,false);for(double x:silent)require(x==0,"host POWER gate changed");}
 require(hostOvers>1000,"host output still clips finite peaks");
 std::cout<<"PASS floating output: "<<frames<<" source frames, "<<overs<<" above-unity samples; legacy raw/clamp parity; finite max/NaN/Inf guard; POWER; 32/64-bit VST3,64/128/256 blocks,WIDTH0/100 exact; "<<hostOvers<<" host above-unity samples; IDs/state unchanged\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
