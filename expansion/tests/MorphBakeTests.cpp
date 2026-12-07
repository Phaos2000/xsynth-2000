// MORPH -> TABLE: the morph sweep bakes one exact morph state per frame.
#include "MorphBake.h"
#include "NewInstanceDefaults.h"
#include <iostream>
#include <vector>
using namespace xs;using namespace xs::table;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static const float*frame(const Baked&b,int f){return b.samples.data()+size_t(f)*b.length;}
static double bright(const Baked&b,int f){const float*x=frame(b,f);double d=0,e=0;for(int i=0;i<b.length;++i){double v=x[i],p=x[(i+b.length-1)%b.length];d+=(v-p)*(v-p);e+=v*v;}return d/std::max(e,1e-12);}
// Harmonic magnitudes (a frame is one cycle, so DFT bin k is harmonic k): phase-independent,
// because PHASE: ALIGN lines each frame up with its neighbours.
static double corr(const Baked&a,int fa,const Baked&b,int fb){
  auto mags=[](const float*x,int n){std::vector<double>m(32);for(int k=1;k<=32;++k){double re=0,im=0;for(int i=0;i<n;++i){double w=6.283185307179586*k*i/n;re+=x[i]*std::cos(w);im-=x[i]*std::sin(w);}m[k-1]=std::hypot(re,im);}return m;};
  auto x=mags(frame(a,fa),a.length),y=mags(frame(b,fb),b.length);double xy=0,xx=0,yy=0;for(int k=0;k<32;++k){xy+=x[k]*y[k];xx+=x[k]*x[k];yy+=y[k]*y[k];}return xy/std::sqrt(std::max(xx*yy,1e-24));}
int main(){
  auto s=newInstanceState();s[24]=1; /* VCO1 saw: harmonics for the filter to move */Document users;BakeOptions o;o.frames=8;o.seconds=1.5;
  morph::Set m;m.overlays[0].put(21,.3); /* B: filter cutoff moved */
  auto swept=morph::bakeMorph(s,users,m,o);
  auto a=bakePatch(s,users,o);auto sb=s;sb[21]=.3;auto b=bakePatch(sb,users,o);
  std::cout<<swept.bakeNote<<" | "<<swept.details<<"\n";
  CHECK(swept.frames==8&&swept.length==2048,"shape");
  CHECK(corr(swept,0,a,0)>.999,"frame 0 is A: "<<corr(swept,0,a,0));
  CHECK(corr(swept,7,b,7)>.999,"last frame is B: "<<corr(swept,7,b,7));
  double first=bright(swept,0),last=bright(swept,7),mid=bright(swept,4);
  std::cout<<"brightness A "<<first<<" mid "<<mid<<" B "<<last<<" | plain A "<<bright(a,0)<<".."<<bright(a,7)<<"\n";
  CHECK((first-mid)*(mid-last)>0&&std::max(first,last)>2*std::min(first,last),"brightness moves steadily A > B");
  CHECK(std::abs(bright(a,0)-bright(a,7))<.5*bright(a,0),"plain bake stays put");
  // VECTOR XY: A corner to D corner.
  auto x=s;x[MorphSnapshots]=1;morph::Set v;v.overlays[0].put(21,.6);v.overlays[2].put(21,.3);
  auto xy=morph::bakeMorph(x,users,v,o);auto xd=x;xd[21]=.3;auto d=bakePatch(xd,users,o);
  CHECK(xy.bakeNote.find("XY")!=std::string::npos&&corr(xy,7,d,7)>.999,"XY last frame is D: "<<corr(xy,7,d,7));
  // FREEZE is a separate replay-and-hold path; it must evaluate the sweep too.
  // Compare to independently frozen endpoint patches, not to the continuous bake:
  // FREEZE always uses the expanded path and lets each frame settle.
  BakeOptions frozen=o;frozen.freeze=true;
  auto frozenA=bakePatch(s,users,frozen),frozenB=bakePatch(sb,users,frozen);
  auto frozenSweep=morph::bakeMorph(s,users,m,frozen);
  const double frozenFirst=bright(frozenSweep,0),frozenMid=bright(frozenSweep,4),frozenLast=bright(frozenSweep,7);
  std::cout<<"FREEZE brightness A "<<frozenFirst<<" mid "<<frozenMid<<" B "<<frozenLast
           <<" | endpoint correlation "<<corr(frozenSweep,0,frozenA,0)<<", "<<corr(frozenSweep,7,frozenB,7)<<"\n";
  CHECK(frozenSweep.frames==8&&frozenSweep.length==2048,"frozen sweep shape");
  CHECK(corr(frozenSweep,0,frozenA,0)>.999,"frozen frame 0 is A");
  CHECK(corr(frozenSweep,7,frozenB,7)>.999,"frozen last frame is B");
  CHECK((frozenFirst-frozenMid)*(frozenMid-frozenLast)>0&&std::max(frozenFirst,frozenLast)>2*std::min(frozenFirst,frozenLast),"frozen brightness moves steadily A > B");
  auto frozenXY=morph::bakeMorph(x,users,v,frozen),frozenD=bakePatch(xd,users,frozen);
  CHECK(frozenXY.bakeNote.find("XY")!=std::string::npos&&corr(frozenXY,7,frozenD,7)>.999,"frozen XY last frame is D");
  // A path staying at B still replays a fresh engine per frozen frame.
  // The sweep's cached values from the previous replay cannot stand in for
  // initializing the new engine.
  auto heldB=morph::bakeMorph(s,users,m,frozen,morph::BakePath{1,0,1,0});
  for(int f=0;f<heldB.frames;++f)
    CHECK(corr(heldB,f,frozenB,f)>.999,"constant B path frame "<<f<<" matches B: "<<corr(heldB,f,frozenB,f));
  // The requested frame count limits retained adaptive frames, not the
  // dense morph trajectory. The same dense render must yield the same
  // retained frames as the direct adaptive bake.
  for(bool freeze:{false,true}){
    BakeOptions adaptive=o;adaptive.frames=8;adaptive.length=256;adaptive.seconds=.75;adaptive.freeze=freeze;adaptive.adaptive=true;
    auto dense=adaptive;dense.adaptive=false;dense.frames=freeze?64:analyze::MaxFrames;
    auto reference=morph::bakeMorph(s,users,m,dense);adaptFrames(reference,adaptive.frames);
    auto reduced=morph::bakeMorph(s,users,m,adaptive);
    double worst=0;if(reduced.samples.size()==reference.samples.size())for(size_t i=0;i<reduced.samples.size();++i)
      worst=std::max(worst,std::abs(double(reduced.samples[i])-reference.samples[i]));
    std::cout<<(freeze?"frozen":"continuous")<<" adaptive count "<<reduced.frames<<" / reference "<<reference.frames
             <<" | peak sample error "<<worst<<" | map equal "<<(reduced.positions==reference.positions)<<"\n";
    CHECK(reduced.frames<=adaptive.frames&&validPositions(reduced.positions,reduced.frames),"adaptive morph dimensions/map");
    CHECK(reduced.samples==reference.samples&&reduced.positions==reference.positions,"adaptive morph matches dense trajectory then reduction");
  }
  // AtNoteOn holds discrete switches at the custom path's initial B state
  // even when the path later moves towards A and a new engine replays.
  auto switched=s;switched[MorphSwitch]=1;
  morph::Set switchSet;switchSet.overlays[0].put(24,0);
  auto noteOn=morph::sweep(switchSet,switched,frozen,morph::BakePath{1,0,0,0});
  for(int replay=0;replay<2;++replay){
    auto engine=std::make_unique<Engine>();engine->state=switched;engine->reset(48000);
    noteOn(*engine,-.05);CHECK(engine->state[24]==0,"nondefault start sets discrete B during preroll");
    noteOn(*engine,frozen.seconds);CHECK(engine->state[24]==0,"AtNoteOn retains initial B discrete value at end");
  }
  // The live patch and the morph set are untouched; an empty morph is refused.
  CHECK(s[21]==newInstanceState()[21]&&m.overlays[0].count==1,"inputs untouched");
  bool threw=false;try{morph::bakeMorph(s,users,morph::Set{},o);}catch(const std::runtime_error&){threw=true;}CHECK(threw,"empty morph refused");
  {std::atomic<bool> cancel{true};ResynthControl ctl;ctl.cancel=&cancel;
   for(bool freeze:{false,true}){BakeOptions q=o;q.freeze=freeze;bool stopped=false;
     try{morph::bakeMorph(s,users,m,q,{},ctl);}catch(const std::runtime_error&e){stopped=std::string(e.what())=="Cancelled";}
     CHECK(stopped,"pre-cancelled morph sweep, freeze="<<freeze);}}
  std::cout<<passes<<" passed, "<<fails<<" failed\n";return fails?1:0;}
