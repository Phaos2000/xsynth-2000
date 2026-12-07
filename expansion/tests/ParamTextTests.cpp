// GPL-2.0-or-later. Host parameter display/entry unit conversions.
#include "ParamText.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
void near(double actual,double expected,double tolerance,const char* message){
  check(std::abs(actual-expected)<=tolerance,message);
}
int main(){
  try{
    const text::Context c{};
    int count=0;
    for(int lfo=0;lfo<4;++lfo){
      int id=lfoParam(lfo,0);
      check(text::owns(id),"LFO rate not owned by shared host converter");
      for(int k=0;k<=1000;++k){
        const double n=k/1000.,hz=.01*std::pow(10.,4*n);
        char label[64]{};
        check(text::format(id,n,c,label,sizeof label),"LFO rate format");
        double parsed=-1;
        check(text::parse(id,label,c,parsed),"LFO rate text roundtrip");
        near(text::plain(id,parsed,c),hz,.005000001,"LFO rate display precision");
        near(text::plain(id,n,c),hz,1e-12,"LFO Hz plain mapping");
        near(text::fromPlain(id,hz,c),n,1e-12,"LFO Hz inverse mapping");
        ++count;
      }
      double n=-1;
      check(text::parse(id,"0.01 Hz",c,n)&&n==0,"LFO minimum Hz text");
      check(text::parse(id,"0.05 Hz",c,n)&&n>0&&n<.25,"LFO text below old minimum");
      check(text::parse(id,"100.00 Hz",c,n)&&n==1,"LFO maximum Hz text");
      check(text::fromPlain(id,0,c)==0&&text::fromPlain(id,1000,c)==1,"LFO plain bounds");
      check(!text::parse(id,"0.01 ms",c,n)&&!text::parse(id,"nan Hz",c,n),"LFO reject invalid units/nonfinite");
    }
    for(int id:{MorphPosition,MorphYPosition,MorphDepth,MorphGlide}){
      check(text::owns(id),"MORPH continuous unit not owned");
      for(int k=0;k<=1000;++k){
        const double n=k/1000.;
        const double expected=id==MorphDepth?200*n-100:id==MorphGlide?500*n*n:100*n;
        char label[64]{},editorLabel[64]{};
        check(text::format(id,n,c,label,sizeof label),"MORPH format");
        extraText(id,n,editorLabel,sizeof editorLabel);
        check(!std::strcmp(label,editorLabel),"MORPH host/editor display agreement");
        double parsed=-1;
        check(text::parse(id,label,c,parsed),"MORPH text roundtrip");
        near(text::plain(id,parsed,c),expected,.050000001,"MORPH display precision");
        near(text::plain(id,n,c),expected,1e-12,"MORPH plain value");
        near(text::fromPlain(id,expected,c),n,1e-12,"MORPH inverse plain mapping");
        ++count;
      }
      double n=-1;
      check(text::parse(id,"0.25",c,n)&&n==.25,"MORPH existing unitless normalized input");
      check(!text::parse(id,"10 Hz",c,n)&&!text::parse(id,"inf",c,n),"MORPH reject invalid units/nonfinite");
    }
    double n=-1;
    check(text::parse(MorphDepth,"-100.0%",c,n)&&n==0,"MORPH negative depth endpoint");
    check(text::parse(MorphDepth,"+100.0%",c,n)&&n==1,"MORPH positive depth endpoint");
    check(text::parse(MorphDepth,"0.0%",c,n)&&n==.5,"MORPH depth zero");
    check(text::parse(MorphGlide,"5.0 ms",c,n)&&n==.1,"MORPH glide default");
    check(text::parse(MorphGlide,"0.5 s",c,n)&&n==1,"MORPH glide seconds");
    check(text::fromPlain(MorphDepth,-200,c)==0&&text::fromPlain(MorphDepth,200,c)==1,"MORPH depth bounds");
    check(text::fromPlain(MorphGlide,-10,c)==0&&text::fromPlain(MorphGlide,600,c)==1,"MORPH glide bounds");
    for(int id:{MorphPosition,MorphYPosition})
      check(text::fromPlain(id,-10,c)==0&&text::fromPlain(id,110,c)==1,"MORPH position bounds");
    for(int id:std::initializer_list<int>{MorphSource,MorphCurve,MorphSnapshots,MorphSwitch,MorphImpulse,MorphYSource,lfoParam(1,1),LfoFeaturesFirst}){
      char label[64]{};
      check(!text::owns(id)&&!text::format(id,0,c,label,sizeof label),"Unrelated control dispatch changed");
    }
    std::cout<<"PASS "<<count<<" LFO and MORPH physical text/plain mappings, bounds and legacy input\n";
  }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
