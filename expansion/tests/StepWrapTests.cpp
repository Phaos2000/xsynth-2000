// GPL-2.0-or-later. STEP frame reads switch frames only at a cycle wrap
// (approved 2026-12-05); MORPH and steady positions are unchanged.
#include <cstring>
#include "TableHoldBatch.h"
#include <iostream>
#include <stdexcept>
using namespace xs::table;
static int assertions=0;
static void check(bool ok,const char*what){++assertions;if(!ok)throw std::runtime_error(what);}
static Table twoFrames(){Table t;t.frames=4;t.length=64;t.pcm.resize(256);for(int f=0;f<4;++f)for(int i=0;i<64;++i)t.pcm[f*64+i]=float(f+1)*.1f+i*1e-4f;
  Level l;l.length=64;l.harmonic=1;l.samples=t.pcm;t.levels.push_back(l);return t;}
static int frameOf(float v){return int(v*10+.5f)-1;}
int main(){try{
  auto t=twoFrames();
  auto analytic=[](float,float,int,float,int){return 0.f;};
  for(Frame mode:{Frame::Step,Frame::Morph})for(Sample sample:{Sample::Hold,Sample::Linear,Sample::Band}){
    Selection s;s.data=&t;s.source=1;s.sample=sample;s.frame=mode;
    // Scalar head: 100 samples per cycle at sr 48000.
    Oscillator::Head h;h.assign(s);bool wrapped=false;double hz=480,sr=48000;
    int firstWrap=-1,switched=-1;
    for(int n=0;n<300;++n){float pos=n<30?0.f:1.f;float v=h.read(0,hz,0,pos,0,sr,wrapped,analytic);
      if(wrapped&&firstWrap<0&&n>=30)firstWrap=n;
      if(switched<0&&frameOf(v)==3)switched=n;}
    if(mode==Frame::Step)check(switched==firstWrap&&switched>30,"STEP head switched mid-cycle");
    else check(switched==30,"MORPH head must follow position at once");
    // Batches: 4 members with different phases each switch at their own wrap.
    for(int kind=0;kind<2;++kind){Oscillator::Head m[4];Oscillator::Head*p[4];for(int i=0;i<4;++i){m[i].assign(s);m[i].phase[0]=i*.23;p[i]=&m[i];}
      int at[4]={-1,-1,-1,-1},wrap1[4]={-1,-1,-1,-1};
      for(int n=0;n<300;++n){float pos=n<30?0.f:1.f;bool w[4]{};alignas(16)float out[4];
        if(kind==0||sample!=Sample::Hold){_mm_store_ps(out,MemberTableBatch::read<4>(p,0,_mm_set1_ps(480),_mm_setzero_ps(),pos,sr,w,nullptr));}
        else{auto plan=HoldBatch::prepare<4>(p,_mm_set1_ps(480),pos,sr);_mm_store_ps(out,HoldBatch::read<4>(plan,0,w));}
        for(int i=0;i<4;++i){if(w[i]&&wrap1[i]<0&&n>=30)wrap1[i]=n;if(at[i]<0&&frameOf(out[i])==3)at[i]=n;}}
      for(int i=0;i<4;++i){if(mode==Frame::Step&&at[i]!=wrap1[i])std::cerr<<"kind "<<kind<<" sample "<<int(sample)<<" lane "<<i<<" at "<<at[i]<<" wrap "<<wrap1[i]<<"\n";if(mode==Frame::Step)check(at[i]==wrap1[i]&&at[i]>=30,"STEP batch member switched mid-cycle");else check(at[i]==30,"MORPH batch must follow position at once");}
      check(mode!=Frame::Step||at[0]!=at[1],"members did not switch independently");
    }
  }
  // Steady position: identical to the pre-change reader (frame chosen at once).
  {Selection s;s.data=&t;s.source=1;s.sample=Sample::Hold;s.frame=Frame::Step;Oscillator::Head h;h.assign(s);bool w;
   float v=h.read(0,480,0,.7f,0,48000,w,[](float,float,int,float,int){return 0.f;});check(frameOf(v)==2,"initial STEP frame not immediate");}
  // Multi-cycle tables (rootBin 4): a sync master reports every note cycle (100
  // samples), while STEP frame changes still wait for the table restart (400).
  {auto m4=twoFrames();m4.rootBin=4;auto analytic=[](float,float,int,float,int){return 0.f;};
   for(Sample sample:{Sample::Hold,Sample::Linear,Sample::Band}){Selection s;s.data=&m4;s.source=1;s.sample=sample;s.frame=Frame::Step;
    Oscillator::Head h;h.assign(s);bool w=false;int wraps=0,switched=-1;
    for(int n=0;n<4000;++n){float v=h.read(0,480,0,n<30?0.f:1.f,0,48000,w,analytic);wraps+=w;if(switched<0&&frameOf(v)==3)switched=n;}
    check(wraps>=39&&wraps<=41,"multi-cycle head must report each note cycle");
    check(switched>=390&&switched<=410,"multi-cycle STEP frame must wait for the table restart");
    for(int kind=0;kind<2;++kind){Oscillator::Head m[4];Oscillator::Head*p[4];for(int i=0;i<4;++i){m[i].assign(s);m[i].phase[0]=i*.23;p[i]=&m[i];}
     int count[4]{};
     for(int n=0;n<4000;++n){bool w4[4]{};
      if(kind==0||sample!=Sample::Hold)MemberTableBatch::readCycle<4>(p,0,_mm_set1_ps(480),_mm_setzero_ps(),.5f,48000,w4,nullptr);
      else{auto plan=HoldBatch::prepare<4>(p,_mm_set1_ps(480),.5f,48000);HoldBatch::readCycle<4>(plan,0,w4);}
      for(int i=0;i<4;++i)count[i]+=w4[i];}
     for(int i=0;i<4;++i)check(count[i]>=39&&count[i]<=41,"multi-cycle batch must report each note cycle");}
   }}
  std::cout<<"PASS STEP wrap "<<assertions<<" assertions: scalar, member and HOLD batches switch at each member's wrap; MORPH and steady positions unchanged; multi-cycle tables report every note cycle\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
