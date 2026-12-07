// GPL-2.0-or-later. WAVE PROGRAMMER phase 1, portable parts: grid rulers,
// paint/hit-test mapping, lenient WAV reading and export -> import roundtrip.
#include "Core.h"
#include "WaveImport.h"
#include "WaveAnalyze.h"
#include "WaveConvert.h"
#include "ProgrammerGrid.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
static int assertions=0;
static void check(bool ok,const char*what){++assertions;if(!ok)throw std::runtime_error(what);}
static std::vector<uint8_t> wav16(const std::vector<float>&x,const std::string&extra={}){
  std::vector<uint8_t>b;auto put=[&](uint32_t v,int n){for(int i=0;i<n;++i)b.push_back(uint8_t(v>>(8*i)));};
  size_t data=x.size()*2;b.insert(b.end(),{'R','I','F','F'});put(uint32_t(4+24+extra.size()+8+data),4);b.insert(b.end(),{'W','A','V','E','f','m','t',' '});
  put(16,4);put(1,2);put(1,2);put(48000,4);put(96000,4);put(2,2);put(16,2);b.insert(b.end(),extra.begin(),extra.end());
  b.insert(b.end(),{'d','a','t','a'});put(uint32_t(data),4);for(float v:x)put(uint16_t(int16_t(std::lround(v*32767))),2);return b;}
int main(){try{
  namespace g=programmerGrid;
  // 1. Rulers: every control edge is a column edge; zones are on the 28 px pitch.
  for(int c=0;c<12;++c)for(int k=1;c+k<=12;++k){auto r=g::cell(c,k,g::ToolsY);check(r.x==12+56*c&&r.w==56*k-8,"column equation");check(r.right()<=g::Margin+g::Span,"cell beyond span");}
  for(int y:{g::TitleY,g::TargetY,g::StripY,g::CanvasY,g::ToolsY,g::Command1Y,g::Command2Y,g::StatusY})check((y-g::Margin)%g::Pitch==0,"zone off the pitch");
  for(int i=0;i<4;++i)check(g::tab(i).x==g::columnX(4+2*i)&&g::tab(i).w==g::spanW(2),"tab cell");
  check(g::title().right()+g::Gutter==g::tab(0).x&&g::table().right()+g::Gutter==g::position().x,"row packing");
  check(g::TitleType==16&&g::ControlType==10&&g::CanvasType==12,"title-only type hierarchy");
  check(g::title()==g::Rect{12,12,216,20},"title geometry unchanged");
  for(int dpi:{96,120,144,168,192,240}){auto r=g::scaled(g::title(),dpi),t=g::scaled(g::tab(0),dpi);
    check(r.right()+g::scaled(g::Gutter,dpi)==t.x&&r.y==t.y&&r.h==t.h,"scaled title and tab geometry");
    check(r.h-g::scaled(g::TitleType,dpi)==g::scaled(g::Unit,dpi),"scaled nominal title vertical clearance");}
  // 2. Scaled rectangles never overlap or leave uneven gaps at fractional scales.
  for(int dpi:{96,120,144,168,192,240})for(int c=0;c<11;++c){auto a=g::scaled(g::cell(c,1,0),dpi),b=g::scaled(g::cell(c+1,1,0),dpi);check(b.x-a.right()==g::scaled(g::columnX(c+1),dpi)-g::scaled(g::columnX(c)+g::Column,dpi),"scaled gutter");check(a.right()<=b.x,"scaled overlap");}
  // 3. Paint and hit-test share the point mapping (periodic, whole pixels).
  for(int n:{32,64,128,256})for(int i=0;i<n;++i){check(g::pointAt(g::pointX(i,n),n)==i,"point mapping roundtrip");}
  for(double v:{-1.,-.5,0.,.25,1.})check(std::abs(g::levelAt(g::levelY(v))-v)<1./(g::plot().h/2-1)+1e-9,"level mapping roundtrip");
  check(g::levelY(1)>=g::plot().y&&g::levelY(-1)<g::plot().bottom(),"levels inside the plot");
  // 4. Lenient reading: damaged headers and bad hints load with notes; strict mode still rejects.
  std::vector<float>cycle(600);for(int i=0;i<600;++i)cycle[i]=float(.5*std::sin(2*Pi*i/600)+.2*std::sin(6*Pi*i/600));
  auto good=wav16(cycle);auto badSize=good;badSize[4]^=0x10;std::vector<std::string>notes;
  bool strict=false;try{table::decodeWave(badSize);}catch(...){strict=true;}check(strict,"strict decode accepted a wrong RIFF size");
  auto lenient=table::decodeWave(badSize,2,&notes);check(lenient.mono.size()==600&&!notes.empty(),"lenient RIFF size");
  std::string badClm="clm ";badClm+=std::string("\x0A\0\0\0",4)+"<!>99999  ";
  notes.clear();auto hinted=table::decodeWave(wav16(cycle,badClm),2,&notes);check(hinted.suggestedLength==0&&notes.size()==1,"bad clm hint ignored with a note");
  strict=false;try{table::decodeWave(wav16(cycle,badClm));}catch(...){strict=true;}check(strict,"strict decode accepted a bad clm hint");
  auto truncated=good;truncated.resize(truncated.size()-101);notes.clear();auto cut=table::decodeWave(truncated,2,&notes);check(cut.mono.size()==(600*2-101)/2&&!notes.empty(),"short data chunk read to its end");
  // 5. AKWF-style 600-sample cycle: detected single cycle, resampled to 2048.
  auto layout=table::analyzeLayout(lenient.mono);check(layout.kind==table::LayoutKind::SingleCycle&&layout.length==600,"600-sample single cycle");
  auto converted=table::convertLayout(lenient.mono,layout);check(converted.length==2048&&converted.frames==1&&converted.resampled,"single cycle to 2048");
  // 6. Export -> import: metadata makes the layout Certain and the samples exact.
  std::vector<float>pcm(256*8);for(int f=0;f<8;++f)for(int i=0;i<256;++i)pcm[f*256+i]=float(.6*std::sin(2*Pi*i/256+f*.3)*(1-f/16.));
  auto t=table::prepareUser(pcm,256,8,"EXPORT");auto bytes=table::encodeWave(t->playback);
  auto back=table::decodeWave(bytes);check(back.suggestedLength==256&&back.mono==pcm,"export roundtrip samples/metadata");
  auto exported=table::analyzeLayout(back.mono,back.suggestedLength);check(exported.confidence==table::Confidence::Certain&&exported.frames==8&&exported.length==256,"exported layout certain");
  std::cout<<"PASS PROGRAMMER "<<assertions<<" assertions: grid rulers at 6 scales, shared point/level mapping, lenient WAV reading with notes, strict mode unchanged, 600-sample single cycle, export->import exact\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
