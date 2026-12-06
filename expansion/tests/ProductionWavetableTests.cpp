// GPL-2.0-or-later. Production-path parity, assets/state/import and RT safety.
#include "Core.h"
#include "DocumentExchange.h"
#include "WaveImport.h"
#define xs pre_wave
#include "pre-wavetable/Core.h"
#undef xs
#include "../tools/prototype/Reader.h"
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <new>
namespace xs {struct DspValidationProbe {
 static std::array<double,8> beforeFilter(const Engine&e){
  if(e.usingLegacy()){auto c=e.continuity();return {c.oscillator[0],c.oscillator[1],c.env[0],c.env[1],c.hz,c.lfo,double(c.active),double(c.active)};}
  const auto&v=e.pool[0];return {v.phase[0],v.phase[1],v.eg[0].value,v.eg[1].value,v.hz,e.lfoPos,double(v.active),double(v.gate)};
 }
 static float rendered(float p,float delta,int wave,float shape,int mode){return Engine::analyticRendered(p,delta,wave,shape,mode);}
 static auto& voices(Engine&e){return e.pool;}
};}
namespace pre_wave {struct DspValidationProbe {
 static std::array<double,8> beforeFilter(const Engine&e){
  if(e.usingLegacy()){auto c=e.continuity();return {c.oscillator[0],c.oscillator[1],c.env[0],c.env[1],c.hz,c.lfo,double(c.active),double(c.active)};}
  const auto&v=e.pool[0];return {v.phase[0],v.phase[1],v.eg[0].value,v.eg[1].value,v.hz,e.lfoPos,double(v.active),double(v.gate)};
 }
};}
std::atomic<bool>watch{false};std::atomic<size_t>allocs{0},frees{0};
void*operator new(size_t n){if(watch)++allocs;if(auto*p=std::malloc(n?n:1))return p;throw std::bad_alloc();}
void*operator new[](size_t n){return ::operator new(n);}
void operator delete(void*p)noexcept{if(watch&&p)++frees;std::free(p);}
void operator delete[](void*p)noexcept{::operator delete(p);}
void operator delete(void*p,size_t)noexcept{::operator delete(p);}
void operator delete[](void*p,size_t)noexcept{::operator delete(p);}
size_t checks=0;void check(bool x,const char*name){++checks;if(!x)throw std::runtime_error(name);}
bool bits(float a,float b){return !std::memcmp(&a,&b,4);}
void set(xs::Engine&e,const xs::State&s){for(int i=0;i<xs::Count;++i)e.set(i,s[i]);}
// Approved calibrated TPT changes postfilter output; compare untouched upstream state exactly.
void oldParity(){
 for(double sr:{44100.,48000.,96000.,192000.})for(int mode=0;mode<12;++mode){
  xs::Engine current;pre_wave::Engine old;auto state=pre_wave::defaults();
  state[24]=(mode%6)/5.;state[25]=((mode+1)%6)/5.;state[pre_wave::Engine1]=state[pre_wave::Engine2]=mode%2;
  if(mode>=6){state[pre_wave::VoiceMode]=1;state[pre_wave::XMode]=.5;state[pre_wave::XDepth]=.2;state[pre_wave::MixerMode]=.2;}
  for(int i=0;i<pre_wave::Count;++i){current.set(i,state[i]);old.set(i,state[i]);}
  current.reset(sr);old.reset(sr);current.note(60,true,.7f);old.note(60,true,.7f);
  for(int n=0;n<12000;++n){if(n==2000){current.set(0,.65);old.set(0,.65);}if(n==8000){current.note(60,false);old.note(60,false);}float a=current.next(),b=old.next();check(std::isfinite(a)&&std::isfinite(b),"Historical comparison nonfinite");check(xs::DspValidationProbe::beforeFilter(current)==pre_wave::DspValidationProbe::beforeFilter(old),"Nonfilter oscillator/envelope/LFO lifecycle changed");}
 }
}
void raster(){
 for(int wave=0;wave<6;++wave)for(float shape:{0.f,.01f,.25f,.5f,.75f,.99f,1.f})for(int n=0;n<4096;++n){
  float phase=n/4096.f,q=std::floor(phase*32)/32;
  float expected=wave==5?(q<std::clamp(xs::oscillator::pulseDuty(shape),1.f/32,31.f/32)?1.f:-1.f):0.f;
  if(wave!=5){ // Independent original formula, including the legacy sine LUT.
   if(wave==0)expected=pre_wave::LegacyEngine::sineSample(q);
   if(wave==1)expected=q<.25f?4*q:q<.75f?2-4*q:4*q-4;
   if(wave==2)expected=2*q-1;if(wave==3)expected=1-2*q;if(wave==4)expected=q<.5f?1.f:-1.f;
  }
  check(bits(xs::DspValidationProbe::rendered(phase,.01f,wave,shape,2),expected),"RASTER32 phase ordering mismatch");
 }
}
void readers(const std::filesystem::path&root){
 const auto&bank=xs::table::factoryBank();prototype::Bank original((root/"artifacts/continuation-review/reader/prepared.p8rd").string().c_str());
 prototype::Bank approved((root/"tests/reference/approved-ethereal.p8rd").string().c_str());
 std::ifstream header(root/"factory/rom/factory.xrom",std::ios::binary);uint8_t h[10]{};header.read(reinterpret_cast<char*>(h),10);
 check(bank.tables.size()>=36&&bank.tables.size()==size_t(h[8]|h[9]<<8),"factory table count matches factory.xrom");
 check(bank.tables[20].id==20&&std::string(bank.tables[20].name.data())=="PAD ETHEREAL","existing ETHEREAL identity changed");
 check(bank.tables[35].id==35&&std::string(bank.tables[35].name.data())=="PAD ETHEREAL #2","appended ETHEREAL identity");
 std::ifstream f(root/"factory/rom/factory.xrom",std::ios::binary);std::vector<uint8_t>canonical{std::istreambuf_iterator<char>(f),{}};
 auto u32=xs::documentState::u32;
 for(size_t i=0;i<bank.tables.size();++i){const auto&t=bank.tables[i];auto entry=canonical.data()+64+32*i;auto offset=u32(entry+12);check(t.frames==16,"factory frames");
  for(size_t j=0;j<t.pcm.size();++j)check(t.pcm[j]==int8_t(canonical[offset+j])/128.f,"factory PCM8 decode changed");
  for(double sr:{44100.,48000.,96000.,192000.})for(double hz:{0.,-220.,37.,220.,2093.,48000.,1e7})for(int mode=0;mode<3;++mode)for(int frame=0;frame<2;++frame)for(int n=0;n<160;++n){
   double phase=n*.173-3;float pos=float(n%97)/96;
   auto a=xs::table::read(t,phase,pos,xs::table::Sample(mode),xs::table::Frame(frame),hz,sr);
   const auto&reference=i==20?approved.tables[0]:i==35?approved.tables[1]:original.tables[i];
   auto b=prototype::read(reference,phase,pos,prototype::Sample(mode),prototype::Frame(frame),hz,sr);check(bits(a,b),"production reader differs from validated prototype");
  }
 }
}
std::vector<uint8_t>waveFile(int format,int bits,int channels,int n,bool extensible=false,int validBits=0){
 using xs::documentState::put;auto u16=[](std::vector<uint8_t>&b,int n){b.push_back(uint8_t(n));b.push_back(uint8_t(n>>8));};
 std::vector<uint8_t>b={'R','I','F','F'};put(b,0);b.insert(b.end(),{'W','A','V','E','J','U','N','K'});put(b,3);b.insert(b.end(),{1,2,3,0});
 b.insert(b.end(),{'f','m','t',' '});put(b,extensible?40:16);u16(b,extensible?0xfffe:format);u16(b,channels);put(b,44100);put(b,44100*channels*(bits/8));u16(b,channels*(bits/8));u16(b,bits);
 if(extensible){u16(b,22);u16(b,validBits?validBits:bits);put(b,0);put(b,format);const uint8_t suffix[]={0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};b.insert(b.end(),suffix,suffix+12);}
 b.insert(b.end(),{'d','a','t','a'});put(b,n*channels*(bits/8));
 for(int i=0;i<n;++i)for(int ch=0;ch<channels;++ch){double x=.5*std::sin(2*xs::Pi*i/64)*(ch?-1:1);
  if(format==3){if(bits==32){float v=float(x);uint32_t vbits;std::memcpy(&vbits,&v,4);put(b,vbits);}else{uint64_t v;std::memcpy(&v,&x,8);for(int j=0;j<8;++j)b.push_back(uint8_t(v>>(j*8)));}}
  else{int valid=validBits?validBits:bits;int64_t v=bits==8?int64_t(128+std::round(x*128)):int64_t(std::round(x*std::ldexp(1.,valid-1)))*(int64_t(1)<<(bits-valid));for(int j=0;j<bits/8;++j)b.push_back(uint8_t(uint64_t(v)>>(j*8)));}
 }
 if(b.size()%2)b.push_back(0);uint32_t length=uint32_t(b.size()-8);for(int j=0;j<4;++j)b[4+j]=uint8_t(length>>(j*8));return b;
}
void importsAndState(){
 using namespace xs;
 for(int bits:{8,16,24,32})for(int ch:{1,2})for(bool ext:{false,true}){auto bytes=waveFile(1,bits,ch,128,ext);auto decoded=table::decodeWave(bytes,0);check(decoded.mono.size()==128,"PCM decode dimensions");auto asset=table::importWave(decoded,64,"PCM");check(asset->playback.frames==2,"PCM frames");}
 for(int bits:{32,64})for(int ch:{1,2})for(bool ext:{false,true}){auto bytes=waveFile(3,bits,ch,128,ext);auto decoded=table::decodeWave(bytes,0);check(decoded.mono.size()==128,"float decode dimensions");}
 auto valid=table::decodeWave(waveFile(1,24,1,128,true,20));check(valid.validBits==20,"extensible valid bits");
 check(table::decodeWave(waveFile(1,16,2,128)).cancellation,"stereo cancellation warning");
 auto bytes=waveFile(1,16,1,128);for(size_t cut=0;cut<bytes.size();++cut){auto broken=bytes;broken.resize(cut);bool rejected=false;try{table::decodeWave(broken);}catch(...){rejected=true;}check(rejected,"truncated WAV accepted");}
 auto single=table::importWave(table::decodeWave(bytes),128,"single");auto multi=table::importWave(table::decodeWave(bytes),64,"multi");
 check(single->playback.frames==1,"single cycle became wavetable");
 for(double phase:{0.,.1,.99})check(bits(table::read(single->playback,phase,0,table::Sample::Hold,table::Frame::Step,130,48000),table::read(single->playback,phase,1,table::Sample::Hold,table::Frame::Morph,130,48000)),"F1 Position effect");
 table::Document doc;doc.slots[0]=single;doc.slots[1]=multi;auto state=defaults();state[oscParam(0,0)]=1;state[oscParam(0,3)]=.7;
 auto encoded=encodeDocument(state,doc);State restored;table::Document again;check(decodeDocument(encoded.data(),encoded.size(),restored,again)&&restored==state,"USER embedded state roundtrip");
 check(again.slots[0]->playback.pcm==single->playback.pcm&&again.slots[1]->playback.pcm==multi->playback.pcm,"embedded USER sample loss");
 for(size_t cut=0;cut<encoded.size();++cut){State unchanged=state;table::Document before=doc;check(!decodeDocument(encoded.data(),cut,unchanged,before)&&unchanged==state&&before.slots==doc.slots,"truncated state not atomic");}
 auto corrupt=encoded;corrupt.back()^=1;check(!decodeDocument(corrupt.data(),corrupt.size(),restored,again),"USER content hash not checked");
}
void rootTransitions(){
 using namespace xs;const auto&bank=table::factoryBank();
 std::vector<std::pair<int,int>>pairs;for(int id:{29,34,31,30,33}){pairs.emplace_back(0,id);pairs.emplace_back(id,0);}for(auto p:{std::pair<int,int>{29,32},{32,33},{31,34},{34,0},{0,1}})pairs.push_back(p);
 for(double sr:{44100.,48000.,96000.,192000.})for(int midi:{36,60,84})for(auto pair:pairs){
  table::Oscillator production;std::array<std::array<float,2>,4>phases{};for(auto&p:phases)p={.317f,.317f};
  table::Selection a,b;a.source=b.source=1;a.data=&bank.tables[pair.first];b.data=&bank.tables[pair.second];a.sample=b.sample=table::Sample::Band;a.frame=b.frame=table::Frame::Morph;
  production.reset(a,phases,0,sr);production.request(b);
  // Both clocks remain independent, even at a zero mix weight.
  double oldPhase=.317f,newPhase=table::transfer(oldPhase,a.root(),b.root(),table::PhaseTransfer::RootNearest),hz=440*std::exp2((midi-69)/12.);
  for(int n=0;n<production.length;++n){oldPhase=table::wrap(oldPhase+hz/a.root()/sr);newPhase=table::wrap(newPhase+hz/b.root()/sr);
   float av=table::read(*a.data,oldPhase,.37f,a.sample,a.frame,hz/a.root(),sr),bv=table::read(*b.data,newPhase,.37f,b.sample,b.frame,hz/b.root(),sr),weight=float(n)/(production.length-1);
   bool wrapped=false;float actual=production.read(0,hz,0,.37f,.5f,sr,wrapped,[](float,float,int,float,int){return 0.f;});
   float expected=weight==0?av:weight==1?bv:av+weight*(bv-av);check(bits(actual,expected),"production ROOT-NEAREST output mismatch");
   check(production.current.phase[0]==oldPhase&&production.target.phase[0]==newPhase,"production root clock retuned");production.advance();
  }
 }
}
void maximumState(){
 using namespace xs;table::Document doc;
 for(int slot=0;slot<2;++slot){std::vector<float>samples(1048576);for(size_t i=0;i<samples.size();++i)samples[i]=float(.4*std::sin(2*Pi*(i%4096)/4096));samples.back()+=slot?.0001f:0;doc.slots[slot]=table::prepareUser(std::move(samples),4096,256,slot?"MAX B":"MAX A");}
 auto s=defaults();s[oscParam(0,0)]=1;s[oscParam(1,0)]=1;s[oscParam(1,2)]=1/15.;auto bytes=encodeDocument(s,doc);check(bytes.size()<table::MaxStateBytes&&bytes.size()>table::MaxCanonicalBytes,"maximum canonical state size");
 std::array<std::array<uint8_t,32>,2>expected;for(int slot=0;slot<2;++slot)expected[slot]=documentState::contentHash(4096,256,doc.slots[slot]->playback.pcm);doc={};
 State restored;table::Document assets;check(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&restored==s,"maximum USER state load");for(int slot=0;slot<2;++slot)check(documentState::contentHash(4096,256,assets.slots[slot]->playback.pcm)==expected[slot],"maximum USER payload differs");
 std::cout<<"PASS maximum8MiB canonical USER payload; serialized bytes="<<bytes.size()<<'\n';
}
void dormantAndPosition(){
 using namespace xs;const auto&bank=table::factoryBank();Engine a,b;auto s=defaults();s[VoiceMode]=1;s[oscParam(0,0)]=.5;s[oscParam(1,0)]=.5;s[oscParam(0,4)]=s[oscParam(1,4)]=1;s[oscParam(0,5)]=s[oscParam(1,5)]=1;
 for(auto*e:{&a,&b}){e->setAssets(&bank);set(*e,s);e->reset(48000);e->note(60,true);}
 for(int n=0;n<6000;++n){if(n%79==0){a.set(24,(n%6)/5.);a.set(1,float(n%101)/100);}check(bits(a.next(),b.next()),"dormant Wave/Shape changed ROM audio");}
 Engine wave,reference;for(auto*e:{&wave,&reference}){e->reset(48000);e->note(60,true);}for(int n=0;n<6000;++n){wave.set(oscParam(0,3),float(n%101)/100);wave.set(oscParam(0,4),(n%3)/2.);check(bits(wave.next(),reference.next()),"dormant table settings changed WAVE audio");}
 Engine position;position.setAssets(&bank);position.set(VoiceMode,1);position.set(oscParam(0,0),.5);position.set(oscParam(0,3),.2);position.set(matrixId(0),1);position.set(matrixId(0,2),1);position.set(PositionRouteFirst,.5);position.note(60,true);for(int n=0;n<512;++n)position.next();check(DspValidationProbe::voices(position)[0].mod[42]==1,"Position modulation span");check(DspValidationProbe::voices(position)[0].tables[0].current.frames.a==15,"Position clamp/frame resolution");
}
void fixedRomCalibration(){
 using namespace xs;const auto&bank=table::factoryBank();table::Document doc;doc.slots[0]=table::prepareUser(bank.tables[0].pcm,bank.tables[0].length,bank.tables[0].frames,"unity reference");
 for(int mode:{0,1})for(int frame:{0,1}){auto s=defaults();s[VoiceMode]=1;s[7]=0;s[23]=.15;s[oscParam(0,0)]=.5;s[oscParam(0,3)]=.37;s[oscParam(0,4)]=mode/2.;s[oscParam(0,5)]=frame;Engine rom,user;
  rom.setAssets(&bank,&doc);set(rom,s);rom.reset(48000);
  s[oscParam(0,0)]=1;user.setAssets(&bank,&doc);set(user,s);user.reset(48000);
  // Enter the configured expanded engine while silent. A legacy-to-expanded
  // transition intentionally starts from its previous analytic signal.
  rom.next();user.next();rom.note(60,true,.7);user.note(60,true,.7);for(int n=0;n<16000;++n){float a=rom.next(),b=user.next();check(bits(a,2*b),"ROM gain must be fixed2x and USER unity, with no per-frame normalization");}}
}
void inaudibleTableClock(){
 using namespace xs;const auto&bank=table::factoryBank();for(double sr:{44100.,48000.,96000.,192000.})for(int sample=0;sample<3;++sample){table::Oscillator a,b;std::array<std::array<float,2>,4>phases{};table::Selection select;select.source=1;select.data=&bank.tables[32];select.gain=2;select.sample=table::Sample(sample);select.frame=table::Frame::Morph;a.reset(select,phases,0,sr);b.reset(select,phases,0,sr);
 for(int n=0;n<4096;++n){if(n%137==0){select.data=&bank.tables[(n/137)%bank.tables.size()];a.request(select);b.request(select);}bool wa=false,wb=false;float p=float(n%997)/996;auto analytic=[](float,float,int,float,int){return 0.f;};float x=a.read(0,523.25,0,p,.5f,sr,wa,analytic,n<1024),y=b.read(0,523.25,0,p,.5f,sr,wb,analytic);check(wa==wb&&a.current.phase==b.current.phase&&a.target.phase==b.target.phase,"muted table clock/sync diverged");if(n>=1024)check(bits(x,y),"unmuting table changed playback");a.advance();b.advance();}}
}
void downstreamInteractions(){
 using namespace xs;const auto&bank=table::factoryBank();table::Document doc;doc.slots[0]=table::importWave(table::decodeWave(waveFile(1,16,1,256)),128,"interaction");
 for(int source:{1,2})for(int xmod:{1,2})for(int sync:{0,1})for(int unison:{0,3})for(int mixer=0;mixer<6;++mixer){
  auto s=defaults();s[VoiceMode]=1;s[Voices]=1;s[Unison]=unison/3.;s[Detune]=.35;s[XMode]=xmod/2.;s[XDirection]=(mixer%2);s[XDepth]=.17;s[27]=sync;s[MixerMode]=mixer/5.;s[FilterType]=(mixer%4)/3.;s[21]=.7;s[7]=.5;
  for(int o=0;o<2;++o){s[oscParam(o,0)]=source/2.;s[oscParam(o,1)]=(o?29:32)/65535.;s[oscParam(o,3)]=.37;s[oscParam(o,4)]=(mixer%3)/2.;s[oscParam(o,5)]=mixer%2;}
  Engine a,b;for(auto*e:{&a,&b}){e->setAssets(&bank,&doc);set(*e,s);e->reset(48000);for(int note:{48,55,60})e->note(note,true,.7f);}
  watch=true;for(int n=0;n<1024;++n){if(n==384)for(auto*e:{&a,&b}){e->set(oscParam(0,1),29/65535.);e->set(oscParam(0,4),1);e->set(oscParam(1,5),1);}float x=a.next(),y=b.next();check(std::isfinite(x)&&bits(x,y),"table sync/XMOD/unison/filter/mixer nondeterminism");}watch=false;
 }
 check(!allocs&&!frees,"table interaction render allocated/freed");
}
void productionAndLifetime(){
 using namespace xs;const auto&bank=table::factoryBank();Engine e;e.setAssets(&bank);e.set(VoiceMode,1);e.set(oscParam(0,0),.5);e.set(oscParam(1,0),.5);e.set(oscParam(0,4),1);e.set(oscParam(0,5),1);e.reset(48000);e.note(60,true);
 allocs=frees=0;watch=true;for(int n=0;n<24000;++n){if(n%7==0)e.set(oscParam(0,1),(n%int(table::factoryBank().tables.size()))/65535.);if(n%11==0)e.set(oscParam(0,4),(n%3)/2.);e.set(oscParam(0,3),float(n%997)/996);check(std::isfinite(e.next()),"rapid production table edit nonfinite");}watch=false;check(!allocs&&!frees,"production ROM render allocated/freed");
 DocumentExchange exchange;Engine user;user.setAssets(&bank);user.set(VoiceMode,1);user.reset(48000);
 auto t=table::importWave(table::decodeWave(waveFile(1,16,1,128)),64,"lifetime");table::Document doc;doc.slots[0]=t;auto s=defaults();s[VoiceMode]=1;s[oscParam(0,0)]=1;
 check(exchange.restore(s,doc),"document publish");int rejected=0;
 for(int block=0;block<300;++block){if(block%2==0&&!exchange.restore(s,doc))++rejected;StateMessage message;const table::Document*assets=nullptr;int owner=-1;
  watch=true;if(exchange.audioRestore(message,assets,owner)){user.setAssets(&bank,assets,owner);set(user,message.value);}if(block==0)user.note(60,true);
  for(int n=0;n<16;++n)check(std::isfinite(user.next()),"USER lifetime nonfinite");exchange.audioPublish(user.state,message.generation,user.assetOwners());watch=false;
 }
 check(!allocs&&!frees,"USER handoff allocated/freed on render");check(exchange.snapshot().second.slots[0]!=nullptr,"USER snapshot lost assets");
 check(PreWavetableCount==147&&OscSourceFirst==147&&PositionRouteFirst==159&&RasterFirst==171&&PreWidthCount==173&&Width==173&&Sustain==174&&Sostenuto==175&&PreDualCount==176&&PreDistortionCount==196&&PreVoicesCount==200&&VoicesExtension==200&&PreAuditCount==201&&CutoffLaw==201&&VcfBFollow==202&&DistLaw==203&&DistQuality==204&&DistOutput==205&&Eg1Shape==206&&Eg2Shape==207&&Eg1Range==208&&Eg2Range==209&&SustainRouteFirst==210&&SustainRouteFirst+11==221&&PreMorphCount==235,"append-only ID map");
 std::cout<<"Bounded document retries="<<rejected<<" Engine bytes="<<sizeof(Engine)<<'\n';
}
int main(int argc,char**argv){try{if(argc==3&&std::string(argv[2])=="--maximum"){maximumState();std::cout<<"PASS maximum USER state "<<checks<<" assertions\n";return 0;}if(argc!=2)return 2;oldParity();raster();readers(argv[1]);importsAndState();rootTransitions();dormantAndPosition();fixedRomCalibration();inaudibleTableClock();downstreamInteractions();productionAndLifetime();std::cout<<"PASS production wavetable integration "<<checks<<" assertions\n";return 0;}catch(const std::exception&e){watch=false;std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
