// GPL-2.0-or-later. Host chunk-boundary decisions and exact note times.
#include "ArpScheduler.h"
#include "Arp.h"
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace xs;
namespace ar=xs::arp;
struct Lane {int id,offset;bool available,continuous;};
struct Event {int position,pitch;ar::Out::Kind kind; bool operator==(const Event&b)const{return position==b.position&&pitch==b.pitch&&kind==b.kind;}};
int checks=0;
static void check(bool c,const char*m){++checks;if(!c)throw std::runtime_error(m);}
static std::vector<Event> replay(int hostBlock,int enableAt){
  ar::Engine arp;
  for(auto &step:arp.pattern.steps)step.on=false; // An enabled ARP should never leak a direct note.
  const int disableAt=101,panicAt=137,secondAt=138;
  std::vector<Event> notes;
  std::array<ar::Out,ar::MinOutCapacity> out{};
  for(int block=0;block<256;block+=hostBlock){
    const int end=std::min(block+hostBlock,256);
    Lane lanes[]={{ArpState,enableAt-block,enableAt>=block&&enableAt<end,false},
                   {ArpState,disableAt-block,disableAt>=block&&disableAt<end,false},
                   {AllNotesOff,panicAt-block,panicAt>=block&&panicAt<end,false}};
    for(int i=0;i<end-block;){
      // The plug-in applies all due automation before requesting the next chunk.
      const int now=block+i;
      if(now==enableAt){arp.settings.state=ar::State::On;lanes[0].available=false;}
      if(now==disableAt){arp.settings.state=ar::State::Off;lanes[1].available=false;}
      if(now==panicAt){arp.panic();lanes[2].available=false;}
      const int n=ar::chunkSamples(lanes,3,i,end-now);
      ar::Input input[2]{};int count=0;
      for(int time:{enableAt,secondAt})if(time>=now&&time<now+n)input[count++]={time-now,60,true,1.f,-1};
      ar::Clock clock;clock.playing=true;clock.ppqValid=true;clock.sampleRate=48000;clock.bpm=120;clock.ppq=double(now)/24000.;
      const int k=arp.process(clock,n,input,count,out.data(),out.size());
      for(int o=0;o<k;++o){const auto&e=out[o];if(e.kind==ar::Out::NoteOn||e.kind==ar::Out::NoteOff)notes.push_back({now+e.offset,e.pitch,e.kind});}
      i+=n;
    }
  }
  return notes;
}
int main(){try{
  check(ar::chunkSamples<Lane>(nullptr,0,0,512)==64,"normal chunk changed");
  check(ar::chunkSamples<Lane>(nullptr,0,0,17)==17,"short block changed");
  Lane lanes[]={{31,7,true,true},{ArpState,17,true,false},{Sustain,63,true,false}};
  check(ar::chunkSamples(lanes,3,0,512)==17,"ignored state boundary");
  lanes[1].available=false;
  check(ar::chunkSamples(lanes,3,17,512)==46,"ignored pedal boundary");
  lanes[2].available=false;
  check(ar::chunkSamples(lanes,3,63,512)==64,"unrelated automation reduced chunk");
  lanes[2]={ArpGate,100,true,true};
  check(ar::chunkSamples(lanes,3,63,512)==1,"continuous ARP ramp not sampled");
  lanes[2]={MorphSnapshots,70,true,false};
  check(ar::chunkSamples(lanes,3,63,512)==7,"MORPH activation boundary ignored");
  for(int offset:{0,17,63}){
    const auto ref=replay(1,offset);
    const std::vector<Event> expected={{101,60,ar::Out::NoteOn},{137,60,ar::Out::NoteOff},{138,60,ar::Out::NoteOn}};
    check(ref==expected,"note leaked through muted ARP or was delayed at a boundary");
    for(int block:{7,17,64,127,256})check(replay(block,offset)==ref,"automation timing depended on host block size");
  }
  std::cout<<"PASS ARP scheduler "<<checks<<" checks; exact on/off/panic at samples 101/137/138, block sizes 1,7,17,64,127,256\n";
  return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
