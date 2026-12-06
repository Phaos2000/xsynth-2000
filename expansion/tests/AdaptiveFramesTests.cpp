// GPL-2.0-or-later. ADAPTIVE FRAMES: the reader's Position map, the frame
// reducer, the saved map (UTBL version 2) and adaptive resynthesis.
#include "Core.h"
#include "WaveResynth.h"
#include <cmath>
#include <iostream>
using namespace xs;using namespace xs::table;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static const double pi=3.14159265358979323846;
int main(){
  // Reader: frames at Position 0, .1 and 1.
  {Table t;t.frames=3;t.length=16;t.positions={0,.1f,1};
   auto a=chooseFrames(t,.05f,Frame::Morph);CHECK(a.a==0&&a.b==1&&std::abs(a.blend-.5f)<1e-5,"first segment "<<a.a<<a.b<<" "<<a.blend);
   auto b=chooseFrames(t,.55f,Frame::Morph);CHECK(b.a==1&&b.b==2&&std::abs(b.blend-.5f)<1e-5,"second segment "<<b.blend);
   auto e=chooseFrames(t,1.f,Frame::Morph);CHECK(e.a==1&&e.b==2&&std::abs(e.blend-1)<1e-6,"end");
   auto z=chooseFrames(t,-1.f,Frame::Morph);CHECK(z.a==0&&z.b==1&&z.blend==0,"start");
   CHECK(chooseFrames(t,.04f,Frame::Step).a==0&&chooseFrames(t,.06f,Frame::Step).a==1&&chooseFrames(t,.6f,Frame::Step).a==2,"step picks the nearest frame");
   Table even=t;even.positions.clear();auto c=chooseFrames(even,.25f,Frame::Morph);CHECK(c.a==0&&c.b==1&&std::abs(c.blend-.5f)<1e-5,"no map = even");}
  // Reducer: 256 frames, still for the first 3/4, then a fast change: few frames kept, most in the change.
  {Converted c;c.frames=256;c.length=256;
   for(int f=0;f<256;++f){double m=f<192?0:(f-192)/63.;for(int i=0;i<256;++i)c.samples.push_back(float(.5*std::sin(2*pi*i/256)+.4*m*m*std::sin(2*pi*7*i/256)));}
   auto dense=c;auto keep=adaptFrames(c,64,-40);
   int late=0;for(int f:keep)late+=f>=192;
   CHECK(c.frames==int(keep.size())&&c.frames<20&&c.frames>=3,"kept "<<c.frames);
   CHECK(late>=c.frames-2,"frames sit in the change "<<late<<"/"<<c.frames);
   CHECK(c.positions.size()==size_t(c.frames)&&c.positions.front()==0&&c.positions.back()==1&&validPositions(c.positions,c.frames),"map valid");
   // Every dense frame is rebuilt from the kept ones within the tolerance.
   Table t;t.frames=c.frames;t.length=256;t.positions=c.positions;double power=0,worst=0;for(float v:dense.samples)power+=double(v)*v;power/=double(dense.samples.size());
   for(int f=0;f<256;++f){auto ch=chooseFrames(t,f/255.f,Frame::Morph);double e=0;
     for(int i=0;i<256;++i){double y=c.samples[size_t(ch.a)*256+i]+ch.blend*(c.samples[size_t(ch.b)*256+i]-c.samples[size_t(ch.a)*256+i]);double d=y-dense.samples[size_t(f)*256+i];e+=d*d;}worst=std::max(worst,e/256);}
   CHECK(10*std::log10(worst/power+1e-30)<=-40+1e-6,"rebuild error "<<10*std::log10(worst/power+1e-30)<<" dB");
   // The budget caps the count.
   auto capped=dense;adaptFrames(capped,4,-120);CHECK(capped.frames==4,"cap "<<capped.frames);
   // A still table collapses to its two ends.
   Converted s;s.frames=64;s.length=64;for(int f=0;f<64;++f)for(int i=0;i<64;++i)s.samples.push_back(float(std::sin(2*pi*i/64)));adaptFrames(s,64);CHECK(s.frames==2,"still table "<<s.frames);}
  // Prepared tables carry the map; bad maps are refused.
  {std::vector<float>pcm(3*16,.1f);auto t=prepareUser(pcm,16,3,"A",0,0,{0,.25f,1});CHECK(t->playback.positions.size()==3,"prepared map");
   bool threw=false;try{prepareUser(pcm,16,3,"A",0,0,{0,.5f,.4f});}catch(const std::exception&){threw=true;}CHECK(threw,"non-increasing map refused");
   threw=false;try{prepareUser(pcm,16,3,"A",0,0,{0,1});}catch(const std::exception&){threw=true;}CHECK(threw,"wrong-size map refused");
   // Saved and loaded: two slots with the same samples, one with a map, one without.
   Document doc;doc.slots[0]=t;doc.slots[1]=prepareUser(pcm,16,3,"A");auto bytes=encodeDocument(defaults(),doc);State s;Document back;
   CHECK(decodeDocument(bytes.data(),bytes.size(),s,back),"decode");
   CHECK(back.slots[0]&&back.slots[0]->playback.positions==t->playback.positions,"map survives saving");
   CHECK(back.slots[1]&&back.slots[1]->playback.positions.empty(),"even table stays even");
   // A tampered map fails the hash check.
   auto bad=bytes;for(size_t i=0;i+4<bad.size();++i)if(!std::memcmp(bad.data()+i,"UTBL",4)){uint32_t v=uint32_t(bad[i+8+32])|uint32_t(bad[i+8+33])<<8;if(v==2){size_t len=size_t(bad[i+4])|size_t(bad[i+5])<<8;bad[i+8+len-5]^=1;break;}}
   CHECK(!decodeDocument(bad.data(),bad.size(),s,back),"tampered map refused");}
  // Adaptive resynthesis: 1 s still tone, then 0.5 s brightening.
  {const double rate=48000,hz=220;std::vector<float>x(size_t(1.5*rate));double ph=0;
   for(size_t i=0;i<x.size();++i){double t=i/rate,m=t<1?0:(t-1)/.5;ph+=hz/rate;x[i]=float(.5*std::sin(2*pi*ph)+.3*m*m*std::sin(2*pi*3*ph)+.2*std::sqrt(m)*std::sin(2*pi*5*ph));}
   ResynthOptions o;o.frames=64;o.length=1024;o.adaptive=true;o.regionStart=.05;o.regionEnd=1.45;auto r=resynthesize(x,rate,o);
   int late=0;for(float p:r.positions)late+=p*1.4+.05>.99;
   std::cout<<"adaptive resynthesis: "<<r.details<<"\n";
   CHECK(r.frames>=3&&r.frames<64&&r.positions.size()==size_t(r.frames),"adaptive frames "<<r.frames);
   CHECK(late>=r.frames*2/3,"frames follow the change "<<late<<"/"<<r.frames);
   o.adaptive=false;auto even=resynthesize(x,rate,o);CHECK(even.frames==64&&even.positions.empty(),"off = even");}
  std::cout<<"PASS AdaptiveFrames "<<passes<<" passed, "<<fails<<" failed\n";return fails;}
