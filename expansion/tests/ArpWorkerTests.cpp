// GPL-2.0-or-later. Differential integration of the portable ARP scheduler
// and production engine worker spans. The VST3 host adapter has its own tests.
#include "Core.h"
#include "ArpScheduler.h"
#include "ArpSlotHost.h"
#include "Morph.h"
#if defined(XSYNTH_WORKER_THREADS)
#ifdef _WIN32
#include "GroupWorkers.h"
#else
#include "PortableWorkers.h"
#endif
#endif
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
namespace ar=xs::arp;
using namespace xs;
namespace {
void require(bool value,const char*message){if(!value)throw std::runtime_error(message);}
struct Hash {
  uint64_t value=1469598103934665603ull;
  template<class T>void add(T x){uint8_t bytes[sizeof(T)];std::memcpy(bytes,&x,sizeof x);for(auto b:bytes)value=(value^b)*1099511628211ull;}
};
struct Point {int sample,id;double value;};
struct HostNote {int sample,pitch,id;bool down;};
struct Lane {int id,offset,previousOffset;bool available,continuous;};
struct Result {
  uint64_t audio=0,state=0,events=0,parallel=0;int transitions=0,modsA=0,modsB=0,outNotes=0;
};
struct Fixture {
  std::unique_ptr<xs::Engine> synth=std::make_unique<xs::Engine>();
  ar::Engine arp;
  ar::SlotTransition transition;
  ar::SlotSelection selection;
  ar::SustainRouter router;
  morph::Runtime morphing;
  unsigned explicitWrites=0;
  Hash audio,state,events;
  int transitions=0,modsA=0,modsB=0,outNotes=0;
  std::vector<Point> points;
  std::vector<HostNote> notes;
  explicit Fixture(int target,bool morphActive){
    auto s=xs::defaults();s[VoiceMode]=1;s[VoicesExtension]=1;s[Unison]=1;s[Width]=1;s[Detune]=.6;
    for(int o=0;o<2;++o){s[oscParam(o,0)]=.5;s[oscParam(o,1)]=(o?8:0)/65535.;s[oscParam(o,3)]=.37;s[oscParam(o,4)]=1;s[oscParam(o,5)]=1;}
    s[XMode]=.5;s[XDepth]=.3;s[MixerMode]=.4;s[7]=.5;
    s[21]=.45;s[22]=.6;s[12]=.9;s[13]=.3;s[14]=.5;s[VcfRoute]=.5;s[VcfBCutoff]=.5;
    s[ArpState]=0;s[ArpRate]=11./11;s[ArpRestart]=1.;s[ArpGate]=(.75-.01)/1.99;s[ArpOrder]=13./14;
    for(int l=0;l<4;++l){s[lfoParam(l,0)]=.55+.1*l;s[lfoParam(l,1)]=.03;s[lfoParam(l,2)]=.2;}
    const bool documentTarget=target==VcfBKeytrackDestination||target==UnisonWidthDestination||target==AmpVolumeDestination||directLfoDepthDestination(target);
    std::array<uint8_t,MatrixSlots> targets{};
    for(int slot=0;slot<2;++slot){
      writeSource([&](int id,double v){s[id]=v;},slot,14+slot);
      if(documentTarget)targets[slot]=uint8_t(target);
      else if(target==42||target==43)s[PositionRouteFirst+slot]=(target-41)/2.;
      else s[ExpandedDestinationFirst+slot]=(target+1)/41.;
      s[matrixId(slot,2)]=slot?.275:.85; // opposite signs
    }
    if(documentTarget){
      if(target==UnisonWidthDestination)s[Width]=.375;
      else if(target==AmpVolumeDestination)s[23]=.125;
      else if(directLfoDepthDestination(target))s[directLfoDepthParameter(target)]=.375;
      else{s[VcfBKeytrack]=.5;s[VcfBCutoff]=.1;}
      // The worker frame's LFO2 changes inside a span while both ARP lanes
      // change on generated events. Reading the last frame's LFO alters audio.
      writeSource([&](int id,double n){s[id]=n;},2,11);
      s[matrixId(2,2)]=.7;targets[2]=uint8_t(target);
    }
    if(morphActive){
      s[MorphSnapshots]=1;s[MorphDepth]=.5;s[MorphPosition]=s[MorphYPosition]=.5;
      s[MorphSourceExtension]=.5;
      s[MorphYSourceExtension]=1.;
    }
    synth->setAssets(&xs::table::factoryBank());synth->reset(48000);
    for(int id=0;id<Count;++id)synth->set(id,s[id]);
    require(effectiveSource(synth->state,0)==14&&effectiveSource(synth->state,1)==15,"ARP sources not selected");
    synth->setMatrixTargets(targets);
    for(int slot=0;slot<2;++slot)
      require(effectiveRouteDestination(routeDestination(synth->state,slot),synth->arpMatrixTargets()[slot])==target,"ARP route destination not selected");
    morph::Set overlays;
    if(morphActive){overlays.overlays[0].put(21,.9);overlays.overlays[1].put(21,.25);}
    morphing.install(overlays,synth->state.data(),*synth);
    arp.settings.collectMs=0;
    arp.pattern.length=4;
    for(int k=0;k<4;++k){auto&step=arp.pattern.steps[k];step.modA=int8_t(k*50-85);step.modB=int8_t(75-k*45);step.tie=k==2;}
    arp.slots[1]=arp.pattern;
    for(int k=0;k<4;++k){auto&step=arp.slots[1].steps[k];step.modA=int8_t(90-k*51);step.modB=int8_t(k*17-60);step.note=12;}
    arp.slots[1].play={true,ar::Order::Chord,1,ar::OctOrder::Up,.125f,.8f,.625f,ar::VelSource::Pattern};
    arp.slots[2]=arp.pattern;arp.slots[2].play.valid=true;arp.slots[2].play.stepBeats=.3f;
    arp.setSlotHook({this,[](void*p,int off,int slot,const ar::Pattern::Play*play,const ar::Settings&before,ar::Settings&after){
      auto&h=*static_cast<Fixture*>(p);
      h.transition.prepare(off,slot,play,off==0?h.explicitWrites:0,before,after,
        [&](int id,double v){return h.morphing.previewBaseWrite(id,v);});
    }});
    // Direct four-note chord and held physical pedal, then generated chord.
    points={{63,Sustain,1},{65,ArpState,.5},{777,ArpSlot,1./3},{6001,ArpSlot,2./3},
            {5301,31,.6},{6017,ArpGate,.25},{10017,ArpState,0},{10063,Sustain,0},
            {10999,AllNotesOff,1},{11017,ArpState,.5}};
    std::stable_sort(points.begin(),points.end(),[](auto a,auto b){return a.sample<b.sample;});
    for(int k=0;k<4;++k){notes.push_back({0,48+k*4,11+k,true});notes.push_back({127+k,48+k*4,11+k,false});}
    for(int k=0;k<4;++k){notes.push_back({140+k,55+k*3,21+k,true});notes.push_back({10211+k,55+k*3,21+k,false});}
    for(int k=0;k<3;++k)notes.push_back({11019+k,50+k*5,31+k,true});
    std::stable_sort(notes.begin(),notes.end(),[](auto a,auto b){return a.sample<b.sample;});
  }
  void write(int id,double value){
    if(!morphing.write(id,value,*synth))synth->set(id,value);
  }
  void applyPoint(const Point&p){
    if(p.id==Sustain)router.physical=p.value>=.5;
    else if(p.id==ArpSlot)selection.request(arp,discrete(ArpSlot,p.value));
    else if(p.id==AllNotesOff){synth->allOff();arp.panic();router.reset();}
    else{explicitWrites|=ar::slotPlayBit(p.id);write(p.id,p.value);}
  }
  void settings(){
    auto&s=synth->state;arp.settings.state=ar::State(discrete(ArpState,s[ArpState]));
    arp.settings.restart=ar::Restart(discrete(ArpRestart,s[ArpRestart]));
    for(int id:ar::SlotPlayIds)ar::setSlotPlayValue(arp.settings,id,s[id]);
  }
  Result run(int hostBlock,bool spans){
#if !defined(XSYNTH_WORKER_THREADS)
    (void)spans;
#endif
    constexpr int total=16384;
    size_t nextPoint=0,nextNote=0;
    morph::TickClock morphTick;
    uint32_t morphNoise=0x6d6f7270u;
    for(int base=0;base<total;base+=hostBlock){
      const int blockEnd=std::min(total,base+hostBlock);
      synth->transport(120,true,base/24000.,true,true);
      int chunkStart=base,chunkEnd=base,outCount=0,outNext=0;
      std::array<ar::Out,ar::MinOutCapacity> out{};
      for(int t=base;t<blockEnd;){
        explicitWrites=0;
        while(nextPoint<points.size()&&points[nextPoint].sample==t)applyPoint(points[nextPoint++]);
        std::array<Lane,16> lanes{};int count=0;
        for(size_t p=nextPoint;p<points.size()&&points[p].sample<blockEnd;++p)
          lanes[count++]={points[p].id,points[p].sample,t-1,true,false};
        if(t==chunkEnd){
          int n=ar::chunkSamples(lanes.data(),count,t,blockEnd-t);
          if(morphing.isActive())n=std::min(n,morphTick.arpSpan());
          transition.reset();settings();
          ar::HostInputs in{};int inCount=0;
          auto route=router.prepare(arp.settings.state!=ar::State::Off,arp.enteringDirect());
          if(route.arpChanged)in[inCount++]={0,0,route.arpValue,0.f,-1,ar::Input::Sustain};
          const bool direct=route.directValue&&!route.deferDirect;
          if((synth->state[Sustain]>=.5)!=direct)synth->set(Sustain,direct?1.:0.);
          while(nextNote<notes.size()&&notes[nextNote].sample<t+n){auto e=notes[nextNote++];
            ar::appendHostInput(in,inCount,{e.sample-t,uint8_t(e.pitch),e.down,e.down?.8f:0.f,e.id,ar::Input::Note});}
          ar::Clock clock{120,true,t/24000.,true,48000};
          outCount=arp.process(clock,n,in.data(),inCount,out.data(),int(out.size()));outNext=0;chunkStart=t;chunkEnd=t+n;
        }
        if(transition.offset>=0&&t==chunkStart+transition.offset){
          ++transitions;events.add(t);events.add(transition.slot);events.add(transition.changed);
          for(unsigned k=0;k<ar::SlotPlayIds.size();++k)if(transition.changed&(1u<<k)){write(ar::SlotPlayIds[k],transition.base[k]);events.add(transition.base[k]);}
          write(ArpSlot,transition.slot/3.);transition.reset();
        }
        while(outNext<outCount&&chunkStart+out[outNext].offset<=t){
          auto e=out[outNext++];events.add(t);events.add(e.kind);events.add(e.pitch);events.add(e.value);events.add(e.noteId);events.add(e.flags);
          switch(e.kind){
            case ar::Out::NoteOn:
              ++outNotes;
              if(morphing.isActive()){
                morphNoise=morphNoise*1664525u+1013904223u;
                morphing.noteOn(e.value,e.pitch,(morphNoise>>8)/16777216.,*synth);
              }
              synth->note(e.pitch,true,e.value,e.noteId);break;
            case ar::Out::NoteOff:synth->note(e.pitch,false,0,e.noteId,(e.flags&ar::Out::KeepPitch)!=0);break;
            case ar::Out::ModA:++modsA;synth->setArpMods(e.value,synth->arpMod(1));break;
            case ar::Out::ModB:++modsB;synth->setArpMods(synth->arpMod(0),e.value);break;
            case ar::Out::ToDirect:if((synth->state[Sustain]>=.5)!=router.physical)synth->set(Sustain,router.physical?1.:0.);break;
            case ar::Out::Panic:synth->allOff();router.reset();break;
          }
        }
        if(morphing.isActive()&&morphTick.due())morphing.tick(*synth,morphing.inputs(*synth));
        int rendered=0;float l[64],r[64];
#if defined(XSYNTH_WORKER_THREADS)
        if(spans){
          const int nextOut=outNext<outCount?chunkStart+out[outNext].offset:-1;
          const int nextSlot=transition.offset>=0?chunkStart+transition.offset:-1;
          const int untilTick=morphing.isActive()?morphTick.untilTick():64;
          int span=ar::renderSpan(lanes.data(),count,t,blockEnd-t,chunkEnd,nextOut,nextSlot,untilTick);
          rendered=synth->nextBlock(l,r,span);
          require(rendered>=1&&rendered<=span,"engine rendered past scheduler boundary");
        }else
#endif
        {synth->next();l[0]=synth->outputLeft();r[0]=synth->outputRight();rendered=1;}
        for(int k=0;k<rendered;++k){require(std::isfinite(l[k])&&std::isfinite(r[k]),"nonfinite output");audio.add(l[k]);audio.add(r[k]);}
        if(morphing.isActive())morphTick.advance(rendered);else morphTick.reset();
        t+=rendered;
      }
      auto published=synth->state;morphing.publish(published);published[Sustain]=router.physical?1.:0.;
      state.add(selection.status(arp).pack());for(double v:published)state.add(v);
    }
    require(transitions>0&&modsA>2&&modsB>2&&outNotes>4,"fixture did not exercise slot, both mods and generated notes");
    uint64_t parallel=0;
#ifdef XSYNTH_WORKER_THREADS
    parallel=synth->parallelSampleCount();require(!synth->blockHazardCount(),"worker ownership hazard");
#endif
    return {audio.value,state.value,events.value,parallel,transitions,modsA,modsB,outNotes};
  }
};
#if defined(XSYNTH_WORKER_THREADS)
// Changes to DIST output/law/quality do not dirty unrelated engine controls.
// The worker prefix must refuse a block while these ramps/fades are active;
// otherwise all worker frames would read the final distortion coefficients.
void distortionWorkerTransitions(int helpers){
#ifdef _WIN32
  xs::GroupWorkers workers(helpers,false);
#else
  xs::PortableWorkers workers(helpers);
#endif
  Fixture serial(6,false),parallel(6,false);
  auto&a=*serial.synth;auto&b=*parallel.synth;
  b.attachWorkers(&workers);
  for(auto*engine:{&a,&b}){
    engine->set(DistMode,double(distortion::FeedbackFold)/double(distortion::ModeCount-1));
    engine->set(DistDrive,.65);engine->set(DistMix,.8);
    engine->setArpMods(.7f,-.4f);
    for(int k=0;k<3;++k)engine->note(48+k*7,true,.8f,k+1);
  }
  auto render=[&](int count,bool refuseFirst){
    bool first=true;
    while(count){
      float l[64],r[64];const int wanted=std::min(count,64);
      int n=b.nextBlock(l,r,wanted);
      require(n>=1&&n<=wanted,"distortion worker span size");
      if(first&&refuseFirst)require(n==1,"distortion edit admitted a non-steady worker block");
      first=false;
      for(int i=0;i<n;++i){
        a.next();float al=a.outputLeft(),ar=a.outputRight();
        require(std::isfinite(al)&&std::isfinite(ar),"distortion worker fixture nonfinite");
        require(!std::memcmp(&al,&l[i],sizeof al)&&!std::memcmp(&ar,&r[i],sizeof ar),"distortion worker transition changed audio");
      }
      count-=n;
    }
  };
  render(1024,false);
  require(b.parallelSampleCount()>0,"distortion fixture never reached worker path");
  struct Edit{int id;double value;};
  for(auto edit:{Edit{DistOutput,.8},Edit{DistLaw,1.},Edit{DistQuality,1.},Edit{DistOutput,.3},Edit{DistLaw,0.},Edit{DistQuality,0.}}){
    uint64_t before=b.parallelSampleCount();
    a.set(edit.id,edit.value);b.set(edit.id,edit.value);
    render(1024,true);
    require(b.parallelSampleCount()>before,"distortion transition did not return to worker path");
  }
  require(!b.blockHazardCount(),"distortion worker ownership hazard");
}
#endif
}
int main(){try{
  _mm_setcsr(_mm_getcsr()|0x8040);
  uint64_t totalParallel=0;int cases=0;
  for(int block:{7,17,63,64,65,127,256})for(int target:{6,8,42,int(VcfBKeytrackDestination),int(UnisonWidthDestination),int(AmpVolumeDestination),int(Lfo2PitchDepthDestination),int(Lfo4FilterDepthDestination)}){
    if(documentMatrixTarget(target)&&block!=63)continue;
    const bool morphActive=target==8;
    Fixture serial(target,morphActive);const auto a=serial.run(block,false);
    std::cout<<block<<' '<<target<<' '<<std::hex<<a.audio<<' '<<a.state<<' '<<a.events<<std::dec<<' '<<a.transitions<<' '<<a.modsA<<' '<<a.modsB<<' '<<a.outNotes<<'\n';
#ifdef XSYNTH_WORKER_THREADS
    for(int helpers:{1,3}){
#ifdef _WIN32
      xs::GroupWorkers workers(helpers,false);
#else
      xs::PortableWorkers workers(helpers);
#endif
      Fixture parallel(target,morphActive);parallel.synth->attachWorkers(&workers);
      const auto b=parallel.run(block,true);
      require(a.audio==b.audio&&a.state==b.state&&a.events==b.events,"ARP worker audio, state or event trace differed");
      if(documentMatrixTarget(target))require(b.parallel>0,"document destination never used workers");
      totalParallel+=b.parallel;
      std::cerr<<"block "<<block<<" target "<<target<<" helpers "<<helpers<<" parallel "<<b.parallel<<'\n';
    }
#endif
    ++cases;
  }
#ifdef XSYNTH_WORKER_THREADS
  require(totalParallel>0,"no samples used worker pool");
  for(int helpers:{1,3})distortionWorkerTransitions(helpers);
#endif
  std::cerr<<"PASS "<<cases<<" ARP/CPU scheduler differential cases; parallel frames "<<totalParallel<<'\n';
  return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
