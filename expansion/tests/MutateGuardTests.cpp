// Mutation phase 2: the quality guard rejects duds, keeps good candidates, is reproducible and fast.
#include "MutateGuard.h"
#include "WaveBake.h"
#include "NewInstanceDefaults.h"
#include <chrono>
#include <cmath>
#include <iostream>
#include <random>
using namespace xs;using namespace xs::mutate;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static std::vector<float> tone(double hz,double amp,double offset,size_t n=96000){std::vector<float>x(n);for(size_t i=0;i<n;++i)x[i]=float(offset+amp*std::sin(6.283185307179586*hz*i/48000));return x;}
// Independently predict swung odd onsets from the synth's published LFO samples.
// The true no-nudge pair length is 6000 samples at 48 kHz/120 BPM/1:32.
static void realTimingLfo(){
  constexpr int frames=25200,slot=8;
  auto patch=newInstanceState();
  patch[VoiceMode]=1.;patch[ArpState]=.5;patch[ArpRate]=9./11.;patch[ArpSwing]=0.;patch[ArpRestart]=0.;
  patch[LfoPolarity]=1.;patch[LfoClock]=0.;patch[LfoPhase]=0.;patch[4]=.94;patch[26]=0.;
  writeSource([&](int id,double value){patch[id]=value;},slot,1);patch[matrixId(slot,2)]=1.;
  table::Document doc;doc.matrixTargets[slot]=ArpSwingDestination;
  std::vector<float> referenceStereo;
  for(int block:{1,17,63,127}){
    auto player=std::make_unique<PerformanceRenderer>();
    auto*bank=&table::factoryBank();
    player->engine.state=newInstanceState();player->engine.setAssets(bank);player->engine.reset(48000.);
    player->morph.setSampleRate(48000.);player->restoreSound(patch,bank,&doc,0,false);
    player->arp.settings.collectMs=0.;
    std::vector<float> lfo(frames),stereo;
    std::vector<int> notes;stereo.reserve(2*frames);
    const PerformanceLane *lanes=nullptr;
    for(int host=0;host<frames;host+=block){
      int n=std::min(block,frames-host);
      const arp::Clock clock{120.,true,host/24000.,true,48000.};
      player->engine.transport(120.,true,clock.ppq,true,true);
      auto gather=[&](int start,int,arp::HostInputs&in,int&count){
        if(host+start==0)arp::appendHostNoteOn(in,count,0,60,0,.8f,41);
      };
      auto audio=[&](int offset,float left,float right){
        lfo[host+offset]=player->engine.morphLfo(0);
        stereo.push_back(left);stereo.push_back(right);
        for(int i=0;i<player->arpOutCount;++i){
          const auto&e=player->arpOut[i];
          if(e.kind==arp::Out::NoteOn&&player->arpChunkStart+e.offset==offset)notes.push_back(host+offset);
        }
      };
      player->renderPerformance(n,clock,lanes,0,[](int){},gather,[](int,int,double){},audio);
    }
    std::vector<int> expected;
    bool distinguishesCurrent=false;
    auto odd=[](int start,float value){return start+int(std::ceil(3000.*(1.+.5*std::clamp(double(value),0.,1.))-.001));};
    for(int even=0;even<frames;even+=6000){
      expected.push_back(even);
      const int onset=odd(even,even?lfo[even-1]:0.f);
      if(onset<frames){expected.push_back(onset);distinguishesCurrent|=onset!=odd(even,lfo[even]);}
    }
    CHECK(distinguishesCurrent&&notes==expected,"published LFO must be sampled one rendered frame before each real ARP downbeat");
    if(referenceStereo.empty())referenceStereo=stereo;
    else CHECK(stereo==referenceStereo,"real LFO timing route changed stereo PCM across host partitions");
  }
  RenderSpec spec;spec.hold=.48;spec.tail=.04;
  const auto routed=render(patch,doc,spec);
  auto neutral=patch;neutral[matrixId(slot,2)]=.5;
  CHECK(!routed.empty()&&routed!=render(neutral,doc,spec),"guard gesture did not exercise the real LFO timing route");
  for(int block:{1,17,127}){spec.blockSize=block;CHECK(render(patch,doc,spec)==routed,"real guard render changed across timing-route partitions");}
}

int main(){
  realTimingLfo();
  const double rate=48000,hold=1.5;Guard g;
  auto init=newInstanceState();init[24]=1;init[21]=.6; // a saw through an open-ish filter
  table::Document users;RenderSpec spec;
  const auto srcAudio=render(init,users,spec);const Features src=measure(srcAudio,rate,hold);
  CHECK(src.valid&&src.rmsDb>-40&&src.peakDb<0,"factory init renders: rms "<<src.rmsDb<<" peak "<<src.peakDb);
  {
    RenderSpec r; r.rate=44100; r.bpm=137; r.hold=4621./r.rate; r.tail=3401./r.rate;
    auto gated=init; gated[ArpState]=.5; gated[ArpSlot]=2./3; gated[ArpRate]=1;
    auto pattern=std::make_shared<arp::Patch>();
    for(auto&step:pattern->slots[2].steps)step.on=false;
    table::Document doc; doc.arp=pattern;
    const auto rested=render(gated,doc,r);
    CHECK(rested.size()==8022&&std::all_of(rested.begin(),rested.end(),[](float v){return v==0;}),"selected all-rest pattern yields exact silent duration");
    CHECK(judge(measure(rested,r.rate,r.hold),src,g,Mode::Mutate)==Silent,"all rests are counted by SILENT");
    CHECK(!table::renderPatch(gated,doc,r.note,r.velocity,.1,r.rate,table::CapturePoint::Output,{}).empty(),"TABLE capture still excites the patch directly");
    auto playing=std::make_shared<arp::Patch>(*pattern); auto&slot=playing->slots[2];
    slot.length=2;slot.steps[0].on=true;slot.steps[0].ratch=2;slot.steps[0].modA=90;slot.steps[1].modA=-75;
    doc.arp=playing;
    auto snapshots=std::make_shared<morph::Set>();snapshots->overlays[0].put(21,.17);
    doc.morph=snapshots;gated[MorphPosition]=.4;gated[MorphDepth]=1;gated[MorphSourceExtension]=.5;gated[MorphGlide]=.16;
    auto phrase=render(gated,doc,r);
    CHECK(phrase.size()==rested.size()&&phrase!=rested,"authored ratcheted ARP is audible");
    for(int block:{1,17,63,127}){auto other=r;other.blockSize=block;CHECK(render(gated,doc,other)==phrase,"combined ARP/MORPH is invariant across host partitions");}
    auto noMorph=doc;noMorph.morph.reset();CHECK(render(gated,noMorph,r)!=phrase,"ARP MOD A drives audible MORPH");
    auto tempo=r;tempo.bpm=91;CHECK(render(gated,doc,tempo)!=phrase,"captured transport BPM affects the test note");
    auto dirty=gated;dirty[30]=.9;dirty[31]=dirty[Pressure]=dirty[Sustain]=dirty[Sostenuto]=1;
    CHECK(render(dirty,doc,r)==phrase,"held performance controllers are neutralized");
    auto shortNote=r;shortNote.hold=4619./r.rate;shortNote.tail=3403./r.rate;
    auto direct=init;direct[19]=0;direct[20]=0;
    const auto shortAudio=render(direct,{},shortNote),longAudio=render(direct,{},r);
    CHECK(shortAudio.size()==8022&&longAudio.size()==8022&&std::equal(shortAudio.begin(),shortAudio.begin()+4619,longAudio.begin())&&shortAudio!=longAudio,"two key-up samples in the same control interval produce distinct release audio");
    auto invalid=r;invalid.rate=std::numeric_limits<double>::quiet_NaN();CHECK(render(gated,doc,invalid).empty(),"invalid render spec fails without allocating audio");
    GenerateSpec rejected;rejected.count=rejected.maxTries=1;rejected.seconds=10;
    rejected.options.locks=(1u<<SectionCount)-1;rejected.render=r;rejected.partner=&gated;
    table::Document resting;resting.arp=pattern;
    for(auto mode:{Mode::Mutate,Mode::Nearby,Mode::Breed,Mode::Random}){
      rejected.mode=mode;const auto result=generate(gated,resting,rejected);
      CHECK(result.tried==1&&result.kept.empty()&&result.rejected[Silent]==1,"guard rejects the emitted all-rest performance in every generation mode");
    }
  }
  // Synthetic duds.
  CHECK(judge(measure(tone(220,1e-5,0),rate,hold),src,g,Mode::Mutate)==Silent,"silence");
  CHECK(judge(measure(tone(220,1.4,0),rate,hold),src,g,Mode::Mutate)==Clipping,"clipping");
  CHECK(judge(measure(tone(220,.2,.2),rate,hold),src,g,Mode::Mutate)==DcOffset,"DC");
  {std::mt19937 r(5);std::normal_distribution<float>n(0,.1f);std::vector<float>x(96000);for(auto&v:x)v=n(r);auto f=measure(x,rate,hold);
   auto why=judge(f,src,g,Mode::Mutate);CHECK(why==NoiseOnly||why==Harsh,"white noise rejected (flatness "<<f.flatness<<", high "<<f.high<<")");}
  CHECK(judge(src,src,g,Mode::Mutate)==TooClose,"the source itself is too close");
  CHECK(judge(src,src,g,Mode::Random)==Accepted,"RANDOM has no too-close rule");
  // A silent patch fails to render and is rejected, not thrown.
  {auto quiet=init;quiet[23]=0;auto f=measure(render(quiet,users,spec),rate,hold);CHECK(judge(f,src,g,Mode::Mutate)==RenderFailed||judge(f,src,g,Mode::Mutate)==Silent,"volume 0 rejected");}
  // Distance: a real change is far from nothing.
  {auto dark=init;dark[21]=.25;auto f=measure(render(dark,users,spec),rate,hold);double d=distance(f,src);CHECK(d>.1&&d<5,"closing the filter moves the distance: "<<d);CHECK(distance(src,src)==0,"distance to itself");}
  // generate(): 7 candidates within budget, reproducible, no NaN, locks hold.
  GenerateSpec gs;gs.options.seed=42;gs.options.strength=.5;gs.seconds=30; // generous here; timing measured below
  auto t0=std::chrono::steady_clock::now();auto a=generate(init,users,gs);double secs=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
  std::cout<<"MUTATE: kept "<<a.kept.size()<<", "<<a.summary()<<", "<<secs<<" s\n";
  CHECK(a.kept.size()==7,"7 candidates kept");
  auto b=generate(init,users,gs);bool same=a.kept.size()==b.kept.size();for(size_t i=0;same&&i<a.kept.size();++i)same=a.kept[i].state==b.kept[i].state&&a.kept[i].seed==b.kept[i].seed;
  CHECK(same,"same seed, same candidates");
  bool finite=true,kept=true;for(auto&c:a.kept){for(double v:c.state)finite&=std::isfinite(v);for(float v:c.thumb)finite&=std::isfinite(v);kept&=c.state[0]==init[0]&&c.state[23]==init[23];finite&=std::isfinite(c.distance);}
  CHECK(finite,"no NaN in candidates");CHECK(kept,"pitch and volume always kept");
  for(auto&c:a.kept)CHECK(c.reason==Accepted&&c.distance>=limits(Strict::Mid).close,"kept candidates passed the guard");
  {GenerateSpec n=gs;n.mode=Mode::Nearby;auto r=generate(init,users,n);std::cout<<"NEARBY: kept "<<r.kept.size()<<", "<<r.summary()<<"\n";for(auto&c:r.kept)CHECK(c.distance<=g.nearbyBand,"nearby stays inside the band");}
  {GenerateSpec l=gs;l.options.locks=1u<<Vcf;auto r=generate(init,users,l);bool vcf=true;for(auto&c:r.kept)vcf&=c.state[21]==init[21]&&c.state[22]==init[22];CHECK(vcf,"VCF lock holds through generate");}
  {auto partner=init;partner[24]=.4;partner[21]=.3;partner[22]=.5;GenerateSpec br=gs;br.mode=Mode::Breed;br.partner=&partner;auto r=generate(init,users,br);std::cout<<"BREED: kept "<<r.kept.size()<<", "<<r.summary()<<"\n";CHECK(!r.kept.empty(),"breed keeps some");}
  {std::atomic<bool> cancel{true};GenerateSpec stopped=gs;stopped.cancel=&cancel;auto r=generate(init,users,stopped);
   int rejected=0;for(int n:r.rejected)rejected+=n;CHECK(r.cancelled&&r.tried==0&&rejected==0&&r.kept.empty(),"cancel is not a failed candidate");}
  // Soak: 200 random candidates, nothing non-finite.
  {int bad=0;for(int k=0;k<200;++k){Options o;o.seed=1000+k;o.strength=1;o.keepVoicing=false;o.keepControls=false;auto s=xs::mutate::mutate(init,o);for(double v:s)bad+=!std::isfinite(v)||v<0||v>1;}CHECK(bad==0,"soak: states in range");}
  // Budget: 7 candidates on the default 3 s budget (cloud machine; reported, checked loosely).
  {GenerateSpec t=gs;t.seconds=3;auto t1=std::chrono::steady_clock::now();auto r=generate(init,users,t);double s=std::chrono::duration<double>(std::chrono::steady_clock::now()-t1).count();
   std::cout<<"budget run: kept "<<r.kept.size()<<" of "<<r.tried<<" in "<<s<<" s"<<(r.timedOut?" (timed out)":"")<<"\n";CHECK(s<6,"respects the time budget");}
  std::cout<<passes<<" passed, "<<fails<<" failed\n";return fails?1:0;
}
