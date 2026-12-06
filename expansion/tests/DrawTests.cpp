// GPL-2.0-or-later. PCM8 authoring, bounded history and portable state checks.
#include "Core.h"
#include "DrawFrame.h"
#include "ProtectState.h"
#include <iostream>
#include <stdexcept>
static int assertions=0;
void check(bool b,const char*why){++assertions;if(!b)throw std::runtime_error(why);}
int main(){try{
  using namespace xs;
  static_assert(PreAuditCount==201&&PreMorphCount==235&&PreMatrixLineCount==MorphEnd&&CutoffLaw==201&&SustainRouteFirst==210,"DRAW must not add/change parameter IDs (audit appendix 201..234, MORPH 235..244)");
  for(int n:{32,64,128,256}){
    draw::Frame f;f.length=uint16_t(n);draw::stroke(f,0,.25,n-1,.75);
    for(int i=0;i<n;++i)check(f.points[i]==draw::quantize(.25+.5*i/(n-1)),"Skipped mouse indices left holes");
    draw::stroke(f,n-1,.75,0,-1);check(f.points[0]==-128&&f.points[n-1]==96,"Reverse drawing/clamp");
    auto before=f;draw::History history;history.reset(f);
    for(int i=0;i<80;++i){draw::transform(f,draw::Transform::Rotate);history.push(f);}
    int undos=0;while(history.undo(f))++undos;check(undos==24,"Bounded Undo history depth");
    int redos=0;while(history.redo(f))++redos;check(redos==24,"Combined redo history lost operations");
    history.undo(f);draw::transform(f,draw::Transform::Clear);history.push(f);check(!history.redo(f),"New operation retained stale Redo");
    check(std::all_of(f.points.begin(),f.points.begin()+n,[](int8_t x){return x==0;}),"Clear is not zero");
    std::vector<float>dc(n,.25f);auto flat=draw::fromSamples(dc.data(),n,n);check(flat.points[0]==32,"Import silently removed DC");
    draw::transform(flat,draw::Transform::RemoveDC);check(flat.points[0]==0,"Explicit DC removal");
    f=before;draw::transform(f,draw::Transform::Reverse);draw::transform(f,draw::Transform::Reverse);check(f==before,"Reverse is not reversible");
    f=before;draw::transform(f,draw::Transform::Normalize);int peak=0;for(int i=0;i<n;++i)peak=std::max(peak,std::abs(int(f.points[i])));check(peak==127,"Explicit Normalize target");
  }
  std::vector<float>source(256);for(int i=0;i<256;++i)source[i]=float(.25+.2*std::sin(2*Pi*3*i/256));
  for(int n:{32,64,128,256}){
    auto f=draw::fromSamples(source.data(),256,n);auto up=draw::resized(f,256);
    for(int i=0;i<256;++i)check(std::abs(up.points[i]/128.-source[i])<.009,"Cyclic resampling lost low harmonics/DC");
    draw::History history;history.reset(f);history.push(up);
    if(n!=256)check(history.undo(up)&&up==f,"Resolution Undo lost grid/points");else check(!history.canUndo(),"Unchanged resolution consumed Undo history");
  }
  for(int i=0;i<256;++i)source[i]=float(.5*std::sin(2*Pi*40*i/256));
  auto down=draw::fromSamples(source.data(),256,32);for(int i=0;i<32;++i)check(down.points[i]==0,"Downsampling aliased rather than filtered");
  for(int length:{256,1000,4096}){
    draw::Frame f;f.length=64;draw::stroke(f,0,-.5,63,.75);auto samples=draw::playback(f,length);
    for(int i=0;i<length;++i)samples.push_back(float(.33*std::sin(2*Pi*i/length)));
    auto prepared=table::prepareUser(samples,length,2,"DRAW mixed high resolution",48000,0);
    table::Document doc;doc.slots[3]=prepared;auto metadata=std::make_shared<table::DrawDocument>();
    auto&entry=metadata->slots[3];entry.hash=documentState::contentHash(length,2,samples);
    table::DrawFrame authored;authored.index=0;authored.length=f.length;authored.points=f.points;entry.frames.push_back(authored);doc.draw=metadata;
    auto state=defaults();auto bytes=encodeDocument(state,doc);State restored;table::Document assets;
    check(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&restored==state,"DRAW state roundtrip");
    check(assets.slots[3]->playback.pcm==samples,"DRAW state changed high-resolution samples");
    check(assets.draw&&assets.draw->slots[3].frames[0].length==64&&assets.draw->slots[3].frames[0].points==f.points,"Authored PCM8/grid did not return exactly");
    for(int i=0;i<length;++i)check(assets.slots[3]->playback.pcm[length+i]==samples[length+i],"Editing quantized another USER frame");
    // DRAW is optional authoring data (wavetable editor phase 0a): inconsistent
    // metadata is dropped, while the hash-verified audio still loads.
    auto corrupt=bytes;corrupt[corrupt.size()-64]^=1;check(decodeDocument(corrupt.data(),corrupt.size(),restored,assets)&&!assets.draw&&assets.slots[3],"Inconsistent DRAW metadata was not dropped cleanly");
    auto legacy=doc;legacy.draw.reset();auto plain=encodeDocument(state,legacy);
    check(plain.size()<bytes.size()&&decodeDocument(plain.data(),plain.size(),restored,assets)&&!assets.draw,"Old XSED7 acquired authoring metadata");
    doc.slots[3]=table::prepareUser(std::vector<float>(length,.1f),length,1,"Later import");
    auto imported=encodeDocument(state,doc);check(decodeDocument(imported.data(),imported.size(),restored,assets)&&!assets.draw,"Ordinary import retained stale authoring");
  }
  // Full 16-USER document plus DRAW and PROTECT uses all20 optional chunks.
  table::Document full;auto meta=std::make_shared<table::DrawDocument>();
  for(int slot=0;slot<16;++slot){draw::Frame f;f.length=32;draw::stroke(f,0,-.8+slot*.02,31,.7-slot*.01);
    auto pcm=draw::playback(f,256);full.slots[slot]=table::prepareUser(pcm,256,1,"Full slot");
    auto&entry=meta->slots[slot];entry.hash=documentState::contentHash(256,1,pcm);table::DrawFrame authored;authored.index=0;authored.length=f.length;authored.points=f.points;entry.frames.push_back(authored);
  }full.draw=meta;
  auto packed=protect::encodeHost(defaults(),full,true);check(documentState::u32(packed.data()+20)==20,"Full DRAW/PROTECT chunk count");
  State restored;table::Document recovered;bool enabled=false;
  check(decodeDocument(packed.data(),packed.size(),restored,recovered)&&protect::readHost(packed,enabled)&&enabled,"Full DRAW/PROTECT document failed");
  for(int slot=0;slot<16;++slot)check(recovered.slots[slot]->playback.pcm==full.slots[slot]->playback.pcm&&recovered.draw->slots[slot].frames[0].points==meta->slots[slot].frames[0].points,"Full document lost USER/authored data");
  check(protect::encodeHost(restored,recovered,enabled)==packed,"Full DRAW/PROTECT roundtrip not byte-exact");
  std::cout<<"PASS DRAW "<<assertions<<" assertions; four resolutions, filtered cyclic resampling, explicit transforms,24-operation Undo/Redo; History="<<sizeof(draw::History)<<"bytes; exact authored/high-resolution state roundtrip and20-chunk full USER/PROTECT case\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
