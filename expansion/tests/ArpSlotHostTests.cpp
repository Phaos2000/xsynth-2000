// GPL-2.0-or-later. Portable live slot host boundary, saved PARM and automation precedence.
#include "Core.h"
#include "ArpSlotHost.h"
#include "Morph.h"
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace xs;
namespace ar=xs::arp;
int checks=0;
void check(bool c,const char*m){++checks;if(!c)throw std::runtime_error(m);}
struct Host {
  ar::Engine arp; ar::SlotTransition transition; unsigned explicitWrites=0;
  std::array<double,Count> params{};
  std::vector<int> notes,offs,commits;
  Host(){
    arp.settings.state=ar::State::On;arp.settings.restart=ar::Restart::Song;arp.pattern.length=4;
    arp.slots[1].length=4;for(auto&s:arp.slots[1].steps)s.note=12;
    arp.slots[1].play={true,ar::Order::Down,1,ar::OctOrder::Up,.5f,.8f,.625f,ar::VelSource::Pattern};
    params[ArpRate]=7./11;params[ArpGate]=(1.-.01)/1.99;params[ArpSwing]=0.;
    arp.setSlotHook({this,[](void*p,int off,int slot,const ar::Pattern::Play*play,const ar::Settings&before,ar::Settings&after){
      auto&h=*static_cast<Host*>(p);h.transition.prepare(off,slot,play,off==0?h.explicitWrites:0,before,after,[](int,double v){return v;});
    }});
  }
  void run(int block,int automation=-1,bool keep=false,bool cancel=false){
    arp.keepSettings=keep; int total=68000;
    for(int hostStart=0;hostStart<total;hostStart+=block){
      int end=std::min(total,hostStart+block);
      for(int t=hostStart;t<end;){
        explicitWrites=0;
        if(t==17)arp.selectSlot(1);
        if(cancel&&t==341)arp.selectSlot(0);
        if(t==automation){params[ArpGate]=(.6-.01)/1.99;explicitWrites=ar::slotPlayBit(ArpGate);}
        int n=std::min(64,end-t);
        for(int at:{17,automation,cancel?341:-1})if(at>t)n=std::min(n,at-t);
        for(int id:ar::SlotPlayIds)ar::setSlotPlayValue(arp.settings,id,params[id]);
        ar::Clock c;c.bpm=120;c.playing=true;c.ppqValid=true;c.ppq=t/24000.;
        ar::Input on{0,60,true,1.f};std::array<ar::Out,ar::MinOutCapacity>out{};
        int count=arp.process(c,n,&on,t==0?1:0,out.data(),out.size());
        for(int i=0;i<n;++i){
          if(transition.offset==i){for(unsigned k=0;k<ar::SlotPlayIds.size();++k)if(transition.changed&(1u<<k))params[ar::SlotPlayIds[k]]=transition.base[k];params[ArpSlot]=transition.slot/3.;commits.push_back(t+i);transition.reset();}
          if(t+i<24000)check(params[ArpSlot]==0.,"queued request leaked into saved active slot");
        }
        for(int j=0;j<count;++j){if(out[j].kind==ar::Out::NoteOn)notes.push_back(t+out[j].offset);if(out[j].kind==ar::Out::NoteOff)offs.push_back(t+out[j].offset);}
        t+=n;
      }
    }
  }
};
int main(){try{
  for(int k=0;k<=stepsFor(ArpRate);++k)check(ar::slotRateIndex(float(ArpRateBeats[k]))==k,"serialized division was not canonicalized");
  check(ar::slotRateIndex(.3f)<0,"unsupported custom rate snapped without decision");
  { // The scheduler's future-slot preview must leave the live MORPH base and effective value untouched.
    struct Fake {std::array<double,Count> state{};void set(int id,double v){state[id]=v;}} engine;
    engine.state[ArpGate]=.2;engine.state[ArpSwing]=.4;engine.state[MorphPosition]=.5;engine.state[MorphDepth]=.5;engine.state[MorphCurve]=0.;
    morph::Set overlays;overlays.overlays[0].put(ArpGate,.8);overlays.overlays[0].put(ArpSwing,.1);
    morph::Runtime morph;const auto base=engine.state;morph.install(overlays,base.data(),engine);
    check(morph.isActive(),"MORPH preview fixture inactive");
    const auto previous=engine.state;ar::Pattern pattern;pattern.play.valid=true;pattern.play.gate=1.3f;pattern.play.swing=.6f;
    ar::Settings a,b;ar::SlotTransition transition;transition.prepare(17,1,&pattern.play,0,a,b,[&](int id,double v){return morph.previewBaseWrite(id,v);});
    check(engine.state==previous&&morph.hostValue(engine.state.data(),ArpGate)==.2&&morph.hostValue(engine.state.data(),ArpSwing)==.4,"future ARP slot preview modified live MORPH state");
    for(unsigned k=0;k<ar::SlotPlayIds.size();++k)if(transition.changed&(1u<<k)){int id=ar::SlotPlayIds[k];if(!morph.write(id,transition.base[k],engine))engine.set(id,transition.base[k]);}
    check(std::abs(arpGate(engine.state[ArpGate])-b.gate)<1.e-12&&std::abs(arpSwing(engine.state[ArpSwing])-b.swing)<1.e-12,"preview and exact-sample MORPH write disagreed");
    check(std::abs(morph.hostValue(engine.state.data(),ArpGate)-transition.base[4])<1.e-12,"MORPH published effective instead of saved slot base");
  }
  { // Stopping inside a chunk commits at the release sample, not at the next block.
    Host h;ar::Clock c;c.bpm=120;c.playing=true;c.ppqValid=true;std::array<ar::Out,ar::MinOutCapacity>out{};
    ar::Input on{0,60,true,1.f},off{17,60,false,0.f};h.arp.process(c,64,&on,1,out.data(),out.size());
    h.arp.selectSlot(1);c.ppq=64./24000;h.arp.process(c,64,&off,1,out.data(),out.size());
    check(h.transition.offset==17&&h.transition.slot==1,"when stopped, queued slot did not commit on exact release sample");
  }
  for(int block:{1,7,64,127,512}){
    {Host h;h.run(block);check(h.commits==std::vector<int>{24000},"slot host commit not on loop boundary");check(h.params[ArpSlot]==1./3&&h.params[ArpRate]==4./11,"active slot/rate not saved");check(h.notes==std::vector<int>({0,6000,12000,18000,24000,39000,48000,63000}),"saved slot settings not active over multiple host chunks");check(h.offs==std::vector<int>({3000,9000,15000,21000,30000,42600,54000,66600}),"new saved gate/swing not sustained");}
    {Host h;h.run(block,24000);check(h.commits==std::vector<int>{24000},"automation shifted slot commit");check(h.params[ArpGate]==(.6-.01)/1.99,"same-sample automation lost");check(h.offs==std::vector<int>({3000,9000,15000,21000,28500,41700,52500,65700}),"automation gate not effective at boundary");}
    {Host h;h.run(block,-1,true);check(h.commits==std::vector<int>{24000}&&h.params[ArpRate]==7./11&&h.params[ArpSwing]==0.,"keep-settings altered host playback values");check(h.notes.size()==12&&h.notes.back()==66000,"keep-settings changed old grid");}
    {Host h;h.run(block,-1,false,true);check(h.commits.empty()&&h.params[ArpSlot]==0.,"requesting active slot did not cancel queued selection");}
  }
  std::cout<<"PASS "<<checks<<" live slot host checks\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
