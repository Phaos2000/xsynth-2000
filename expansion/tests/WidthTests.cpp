// GPL-2.0-or-later. Stereo placement, mono compatibility and appended state.
#ifdef XSYNTH_STEAL_CORE_HEADER
#include XSYNTH_STEAL_CORE_HEADER
#else
#include "Core.h"
#endif
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace xs {struct WidthProbe {
 static auto left(const Engine&e){return e.panTargetLeft;}
 static auto right(const Engine&e){return e.panTargetRight;}
 static float rawLeft(const Engine&e){return e.preOutputLeft;}
 static float rawRight(const Engine&e){return e.preOutputRight;}
};}
void require(bool b,const char*why){if(!b)throw std::runtime_error(why);}
struct Levels{double ll=0,rr=0,lr=0,mm=0,peak=0;size_t count=0;void add(float l,float r){ll+=double(l)*l;rr+=double(r)*r;lr+=double(l)*r;double m=(l+r)*.5;mm+=m*m;peak=std::max(peak,double(std::max(std::abs(l),std::abs(r))));++count;}};
void stereoWave(const std::filesystem::path&p,const std::vector<float>&x){std::ofstream f(p,std::ios::binary);auto put=[&](uint32_t v,int n){for(int i=0;i<n;++i)f.put(char(v>>(8*i)));};f.write("RIFF",4);put(36+uint32_t(x.size()*3),4);f.write("WAVEfmt ",8);put(16,4);put(1,2);put(2,2);put(48000,4);put(48000*6,4);put(6,2);put(24,2);f.write("data",4);put(uint32_t(x.size()*3),4);for(float v:x){require(std::abs(v)<1,"audition integer overflow");put(uint32_t(int32_t(std::round(v*8388607))),3);}}
int main(int argc,char**argv){try{using namespace xs;static_assert(Width==173&&Sustain==174&&Sostenuto==175&&PreDualCount==176&&PreDistortionCount==196&&PreVoicesCount==200&&PreAuditCount==201&&PreMorphCount==235,"append only WIDTH");
 for(int count=0;count<4;++count)for(double width:{0.,.25,.5,.75,1.}){Engine e;e.set(VoiceMode,1);e.set(Voices,1);e.set(Unison,count/3.);e.set(Width,width);e.note(60,true);for(int n=0;n<128;++n)e.next();auto l=WidthProbe::left(e),r=WidthProbe::right(e);int members=UnisonCounts[count];for(int m=0;m<members;++m){require(std::abs(l[m]*l[m]+r[m]*r[m]-2)<5e-7,"static panner energy law");require(l[m]>=0&&r[m]>=0,"panner phase inversion");require(l[m]==r[members-1-m],"panner symmetry");if(width==0||members==1)require(l[m]==1&&r[m]==1,"zero-width/single-voice not centered");}}
 for(double rate:{44100.,48000.,96000.})for(int count=0;count<4;++count){Engine reference,wide;for(auto*e:{&reference,&wide}){e->set(VoiceMode,1);e->set(Voices,1);e->set(Unison,count/3.);e->set(Detune,.6);e->set(24,.4);e->set(23,.1);e->reset(rate);for(int pitch:{48,52,55,59})e->note(pitch,true,.7f,pitch);}for(int n=0;n<10000;++n){if(n%211==0)wide.set(Width,double((n/211)%5)/4);float a=reference.next(),b=wide.next();require(a==b,"WIDTH altered centered DSP/phase/detune");require(reference.outputLeft()==a&&reference.outputRight()==a,"WIDTH0 stereo parity");require(std::isfinite(wide.outputLeft())&&std::isfinite(wide.outputRight()),"nonfinite stereo");if(count==0)require(wide.outputLeft()==a&&wide.outputRight()==a,"WIDTH affected unstacked voices");}}
 {std::ifstream f("tests/host-test-preset.XseDev",std::ios::binary);if(!f){f.open("../tests/host-test-preset.XseDev",std::ios::binary);}std::vector<uint8_t>b{std::istreambuf_iterator<char>(f),{}};State s;table::Document d;require(decodeDocument(b.data(),b.size(),s,d),"old173 XSED7 rejected");require(s[Width]==0,"old XSED7 WIDTH default");s[Width]=.75;auto encoded=encodeDocument(s,d);State restored;table::Document again;require(decodeDocument(encoded.data(),encoded.size(),restored,again)&&restored==s,"WIDTH exact state roundtrip");}
 if(argc==2){std::filesystem::path folder=argv[1];std::filesystem::create_directories(folder);std::ofstream csv(folder/"WIDTH-levels.csv");csv<<"unison,material,width,stereo_rms,peak,crest_db,mono_rms,correlation\n";
  for(int count=1;count<4;++count)for(int material=0;material<4;++material)for(int w=0;w<5;++w){Engine e;e.set(VoiceMode,1);e.set(Voices,1);e.set(Unison,count/3.);e.set(Detune,.6);e.set(Width,w/4.);e.set(24,.4);e.set(7,0);e.set(21,1);e.set(23,.13);e.set(11,1);e.reset(48000);if(material==3)for(int note:{48,52,55,59})e.note(note,true,.7f,note);else e.note(material==0?36:material==1?60:84,true,.7f,1);std::vector<float>sound;sound.reserve(384000);Levels m;for(int n=0;n<192000;++n){e.next();float l=e.outputLeft(),r=e.outputRight();m.add(l,r);sound.push_back(l);sound.push_back(r);}double rms=std::sqrt((m.ll+m.rr)/(2*m.count));csv<<UnisonCounts[count]<<','<<material<<','<<w*25<<','<<rms<<','<<m.peak<<','<<20*std::log10(m.peak/rms)<<','<<std::sqrt(m.mm/m.count)<<','<<m.lr/std::sqrt(m.ll*m.rr)<<'\n';const char*names[]={"BASS_C2","MID_C4","HIGH_C6","CHORD_C3_MAJ7"};stereoWave(folder/("UNISON"+std::to_string(UnisonCounts[count])+"_"+names[material]+"_WIDTH"+std::to_string(w*25)+".wav"),sound);}
 }
 std::cout<<"PASS appended WIDTH state; all1/2/4/8 symmetric constant-power endpoints; WIDTH0 parity; phase/detune center invariance at44.1/48/96k; finite rapid parameter transitions\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}

