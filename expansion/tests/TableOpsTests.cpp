// GPL-2.0-or-later. EDIT table commands: duplicate, delete, keyframe shift, morph fill.
#include "TableOps.h"
#include <cmath>
#include <iostream>
using namespace xs::table;using namespace xs::table::edit;
static int fails=0,passes=0;
#define CHECK(c,m) do{if(c)++passes;else{++fails;std::cerr<<"FAIL "<<__LINE__<<": "<<m<<"\n";}}while(0)
static double rms(const float*x,int n){double e=0;for(int i=0;i<n;++i)e+=double(x[i])*x[i];return std::sqrt(e/n);}
int main(){
  const double pi=3.14159265358979323846;const int M=256;TableData t;t.length=M;t.frames=9;t.pcm.assign(size_t(9*M),0.f);
  for(int i=0;i<M;++i){double x=double(i)/M;t.pcm[size_t(i)]=float(.8*std::sin(2*pi*x));               // frame 0: sine
    float saw=0;for(int k=1;k<=20;++k)saw+=float(.5*std::sin(2*pi*k*x)/k);t.pcm[size_t(8*M+i)]=saw;}   // frame 8: band-limited saw
  auto before=t.pcm;int n=morphFill(t,{0,8});CHECK(n==7,"filled 7 frames");
  bool endsKept=true;for(int i=0;i<M;++i)endsKept&=std::abs(t.pcm[size_t(i)]-before[size_t(i)])<1e-5f&&std::abs(t.pcm[size_t(8*M+i)]-before[size_t(8*M+i)])<1e-5f;CHECK(endsKept,"keyframes unchanged");
  double r0=rms(&t.pcm[0],M),r8=rms(&t.pcm[size_t(8*M)],M),r4=rms(&t.pcm[size_t(4*M)],M),expect=std::sqrt(.5*(r0*r0+r8*r8));
  CHECK(std::abs(20*std::log10(r4/expect))<.3,"midpoint keeps power "<<20*std::log10(r4/expect)<<" dB");
  double worst=1;for(int f=1;f<9;++f){double ab=0,aa=0,bb=0;for(int i=0;i<M;++i){double a=t.pcm[size_t((f-1)*M+i)],b=t.pcm[size_t(f*M+i)];ab+=a*b;aa+=a*a;bb+=b*b;}worst=std::min(worst,ab/std::sqrt(aa*bb));}
  CHECK(worst>.9,"smooth sweep "<<worst);
  // Three keys fill two segments; adjacent keys leave nothing between.
  TableData u=t;CHECK(morphFill(u,{0,4,8})==6,"two segments");CHECK(morphFill(u,{3,4})==0,"adjacent keys");
  bool threw=false;try{morphFill(u,{2});}catch(const std::exception&){threw=true;}CHECK(threw,"one key refused");
  TableData odd;odd.length=225;odd.frames=3;odd.pcm.assign(675,0.f);threw=false;try{morphFill(odd,{0,2});}catch(const std::exception&){threw=true;}CHECK(threw,"non power of two refused");
  // Duplicate / delete.
  TableData d=t;duplicateFrame(d,8);CHECK(d.frames==10&&d.pcm.size()==size_t(10*M)&&std::equal(d.pcm.begin()+8*M,d.pcm.begin()+9*M,d.pcm.begin()+9*M),"duplicate");
  deleteFrame(d,0);CHECK(d.frames==9&&d.pcm[0]==t.pcm[size_t(M)],"delete");
  TableData one;one.length=16;one.frames=1;one.pcm.assign(16,0.f);threw=false;try{deleteFrame(one,0);}catch(const std::exception&){threw=true;}CHECK(threw,"last frame kept");
  TableData full;full.length=16;full.frames=256;full.pcm.assign(16*256,0.f);threw=false;try{duplicateFrame(full,0);}catch(const std::exception&){threw=true;}CHECK(threw,"256 cap");
  auto k=shiftKeys({0,3,8},3,true);CHECK((k==std::set<int>{0,3,9}),"keys after insert");k=shiftKeys({0,3,8},3,false);CHECK((k==std::set<int>{0,7}),"keys after delete");
  std::cout<<"PASS TableOps "<<passes<<" passed, "<<fails<<" failed\n";return fails;}
