// GPL-2.0-or-later. Stereo placement, mono compatibility and appended state.
#ifdef XSYNTH_STEAL_CORE_HEADER
#include XSYNTH_STEAL_CORE_HEADER
#else
#include "Core.h"
#endif
#include <filesystem>
#include <fstream>
#include <memory>
#include <iostream>
#include <stdexcept>
namespace xs {struct WidthProbe {
 static auto left(const Engine&e){return e.panTargetLeft;}
 static auto right(const Engine&e){return e.panTargetRight;}
#ifndef XSYNTH_STEAL_CORE_HEADER
 static float targetWidth(const Engine&e){return e.cachedWidth;}
 static bool isolated(const Engine&e,int count){return e.widthRouteCount==count&&!e.routeCount&&!e.routeDestinations&&!e.arpMatrixSlots();}
#endif
 static float rawLeft(const Engine&e){return e.preOutputLeft;}
 static float rawRight(const Engine&e){return e.preOutputRight;}
};}
void require(bool b,const char*why){if(!b)throw std::runtime_error(why);}
struct Levels{double ll=0,rr=0,lr=0,mm=0,peak=0;size_t count=0;void add(float l,float r){ll+=double(l)*l;rr+=double(r)*r;lr+=double(l)*r;double m=(l+r)*.5;mm+=m*m;peak=std::max(peak,double(std::max(std::abs(l),std::abs(r))));++count;}};
void stereoWave(const std::filesystem::path&p,const std::vector<float>&x){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t v,int n){for(int i=0;i<n;++i)f.put(char(v>>(8*i)));};f.write("RIFF",4);put(36+uint32_t(x.size()*3),4);f.write("WAVEfmt ",8);put(16,4);put(1,2);put(2,2);put(48000,4);put(48000*6,4);put(6,2);put(24,2);f.write("data",4);put(uint32_t(x.size()*3),4);for(float v:x){require(std::abs(v)<1,"audition integer overflow");put(uint32_t(int32_t(std::round(v*8388607))),3);}}
#ifndef XSYNTH_STEAL_CORE_HEADER
static void matrixWidth(){
 using namespace xs;
 static_assert(UnisonWidthDestination==82&&DestinationCount==64&&Count==302);
 std::array<uint8_t,MatrixSlots> targets{};
 targets[0]=targets[5]=targets[11]=UnisonWidthDestination;
 for(int slot=0;slot<SourceCount;++slot){
   const bool allowed=slot==0||slot==1||(slot>=6&&slot<=8)||slot>=10;
   require(matrixSourceAllowed(UnisonWidthDestination,slot)==allowed,"Unison Width matrix source domain");
 }
 for(int count=0;count<4;++count){
   auto direct=std::make_unique<Engine>(),routed=std::make_unique<Engine>();
   auto state=defaults();state[VoiceMode]=1;state[Voices]=1;state[Unison]=count/3.;
   state[Detune]=.7;state[Width]=0;state[23]=.2;state[21]=.5;
   direct->state=routed->state=state;
   auto setRoute=[&](int slot,int source,double amount){
     writeSource([&](int id,double n){routed->set(id,n);},slot,source);
     routed->set(matrixId(slot,2),(amount+1)*.5);
   };
   routed->setMatrixTargets(targets);
   setRoute(0,6,1);setRoute(5,4,1);setRoute(11,14,-.5);
   for(auto* e:{direct.get(),routed.get()}){e->reset(48000);e->note(45,true,.75f,45);e->note(64,true,.5f,64);}
   require(WidthProbe::isolated(*routed,2),"voice-only source or width route escaped its global list");
   double base=0,wheel=0;float arp=0;bool connected=true,split=false;
   for(int frame=0;frame<640;++frame){
     if(frame==64){wheel=.75;arp=.25f;}
     if(frame==190){wheel=0;arp=1;}
     if(frame==229){base=.25;routed->set(Width,base);}
     if(frame==288){wheel=1;arp=-1;}
     if(frame==425){
       for(int slot:{0,5,11})routed->set(matrixId(slot,2),.5);
       routed->setMatrixTargets({});connected=false;
     }
     for(auto*e:{direct.get(),routed.get()}){e->set(31,wheel);e->setArpMods(arp,0);}
     double expected=std::clamp(base+(connected?wheel-.5*arp:0.),0.,1.);
     direct->set(Width,expected);
     float a=direct->next(),b=routed->next();
     require(a==b&&direct->outputLeft()==routed->outputLeft()&&direct->outputRight()==routed->outputRight(),"matrix width differs from direct knob in stereo or mono");
     require(routed->state[Width]==base,"width matrix overwrote the patch base");
     if(count)require(WidthProbe::targetWidth(*routed)==float(expected),"wrong effective width after clamp or route removal");
     split|=routed->outputLeft()!=routed->outputRight();
   }
   require(split==(count!=0),"single voice did not stay centered or unison did not spread");
 }
 // Compare each target with the historical direct square-root expression
 // for all members while an LFO moves between its bipolar limits.
 for(int lfo=0;lfo<4;++lfo){
   auto e=std::make_unique<Engine>();auto s=defaults();
   s[VoiceMode]=1;s[Voices]=1;s[Unison]=1;s[Width]=.5;s[lfoParam(lfo,0)]=.95;
   writeSource([&](int id,double n){s[id]=n;},11,lfo?10+lfo:1);s[matrixId(11,2)]=.75;
   std::array<uint8_t,MatrixSlots> tag{};tag[11]=UnisonWidthDestination;
   e->state=s;e->setMatrixTargets(tag);e->reset(48000);e->note(57,true,.7f,57);
   float lowest=1,highest=0;
   for(int frame=0;frame<4096;++frame){
     e->next();
     const float expected=float(std::clamp(.5+.5*e->morphLfo(lfo),0.,1.));
     require(WidthProbe::targetWidth(*e)==expected,"width matrix read the wrong LFO sample");
     lowest=std::min(lowest,expected);highest=std::max(highest,expected);
     auto left=WidthProbe::left(*e),right=WidthProbe::right(*e);
     for(int member=0;member<8;++member){
       const float p=expected*(float(2*member-7)/7);
       require(left[member]==std::sqrt(1-p)&&right[member]==std::sqrt(1+p),"width panner law differs from historical targets");
     }
   }
   require(highest-lowest>.1f,"width LFO fixture too static");
 }
}
#endif
int main(int argc,char**argv){try{using namespace xs;static_assert(Width==173&&Sustain==174&&Sostenuto==175&&PreDualCount==176&&PreDistortionCount==196&&PreVoicesCount==200&&PreAuditCount==201&&PreMorphCount==235,"append only WIDTH");
#ifndef XSYNTH_STEAL_CORE_HEADER
 matrixWidth();
#endif
 for(int count=0;count<4;++count)for(double width:{0.,.25,.5,.75,1.}){Engine e;e.set(VoiceMode,1);e.set(Voices,1);e.set(Unison,count/3.);e.set(Width,width);e.note(60,true);for(int n=0;n<128;++n)e.next();auto l=WidthProbe::left(e),r=WidthProbe::right(e);int members=UnisonCounts[count];for(int m=0;m<members;++m){require(std::abs(l[m]*l[m]+r[m]*r[m]-2)<5e-7,"static panner energy law");require(l[m]>=0&&r[m]>=0,"panner phase inversion");require(l[m]==r[members-1-m],"panner symmetry");if(width==0||members==1)require(l[m]==1&&r[m]==1,"zero-width/single-voice not centered");}}
 for(double rate:{44100.,48000.,96000.})for(int count=0;count<4;++count){Engine reference,wide;for(auto*e:{&reference,&wide}){e->set(VoiceMode,1);e->set(Voices,1);e->set(Unison,count/3.);e->set(Detune,.6);e->set(24,.4);e->set(23,.1);e->reset(rate);for(int pitch:{48,52,55,59})e->note(pitch,true,.7f,pitch);}for(int n=0;n<10000;++n){if(n%211==0)wide.set(Width,double((n/211)%5)/4);float a=reference.next(),b=wide.next();require(a==b,"WIDTH altered centered DSP/phase/detune");require(reference.outputLeft()==a&&reference.outputRight()==a,"WIDTH0 stereo parity");require(std::isfinite(wide.outputLeft())&&std::isfinite(wide.outputRight()),"nonfinite stereo");if(count==0)require(wide.outputLeft()==a&&wide.outputRight()==a,"WIDTH affected unstacked voices");}}
 {std::ifstream f("tests/host-test-preset.XseDev",std::ios::binary);if(!f){f.open("../tests/host-test-preset.XseDev",std::ios::binary);}std::vector<uint8_t>b{std::istreambuf_iterator<char>(f),{}};State s;table::Document d;require(decodeDocument(b.data(),b.size(),s,d),"old173 XSED7 rejected");require(s[Width]==0,"old XSED7 WIDTH default");s[Width]=.75;auto encoded=encodeDocument(s,d);State restored;table::Document again;require(decodeDocument(encoded.data(),encoded.size(),restored,again)&&restored==s,"WIDTH exact state roundtrip");}
 if(argc==2){std::filesystem::path folder=argv[1];std::filesystem::create_directories(folder);std::ofstream csv(folder/"WIDTH-levels.csv");csv<<"unison,material,width,stereo_rms,peak,crest_db,mono_rms,correlation\n";
  for(int count=1;count<4;++count)for(int material=0;material<4;++material)for(int w=0;w<5;++w){Engine e;e.set(VoiceMode,1);e.set(Voices,1);e.set(Unison,count/3.);e.set(Detune,.6);e.set(Width,w/4.);e.set(24,.4);e.set(7,0);e.set(21,1);e.set(23,.13);e.set(11,1);e.reset(48000);if(material==3)for(int note:{48,52,55,59})e.note(note,true,.7f,note);else e.note(material==0?36:material==1?60:84,true,.7f,1);std::vector<float>sound;sound.reserve(384000);Levels m;for(int n=0;n<192000;++n){e.next();float l=e.outputLeft(),r=e.outputRight();m.add(l,r);sound.push_back(l);sound.push_back(r);}double rms=std::sqrt((m.ll+m.rr)/(2*m.count));csv<<UnisonCounts[count]<<','<<material<<','<<w*25<<','<<rms<<','<<m.peak<<','<<20*std::log10(m.peak/rms)<<','<<std::sqrt(m.mm/m.count)<<','<<m.lr/std::sqrt(m.ll*m.rr)<<'\n';const char*names[]={"BASS_C2","MID_C4","HIGH_C6","CHORD_C3_MAJ7"};stereoWave(folder/("UNISON"+std::to_string(UnisonCounts[count])+"_"+names[material]+"_WIDTH"+std::to_string(w*25)+".wav"),sound);}
 }
 std::cout<<"PASS appended WIDTH state; all1/2/4/8 symmetric constant-power endpoints; WIDTH0 parity; phase/detune center invariance at44.1/48/96k; finite rapid parameter transitions\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}

