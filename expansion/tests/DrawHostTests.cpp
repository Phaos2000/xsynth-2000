// GPL-2.0-or-later. Authored USER content through the actual VST3 ABI.
#define main unused_draw_performance_entry
#include "ProductionHostPerformance.cpp"
#undef main
#include "DrawFrame.h"
#include "ProtectState.h"

xs::table::Document authoredDocument(int points,int length,int slots){
 xs::table::Document doc;auto metadata=std::make_shared<xs::table::DrawDocument>();
 for(int slot=0;slot<slots;++slot){xs::draw::Frame frame;frame.length=uint16_t(points);
  for(int n=0;n<points;++n)frame.points[n]=xs::draw::quantize(.12+.55*std::sin(2*xs::Pi*(slot+1)*n/points));
  auto pcm=xs::draw::playback(frame,length);
  for(int n=0;n<length;++n)pcm.push_back(float(.3*std::cos(2*xs::Pi*3*n/length)));
  doc.slots[slot]=xs::table::prepareUser(pcm,length,2,"Authored + untouched frame",48000,0);
  auto&entry=metadata->slots[slot];entry.hash=xs::documentState::contentHash(length,2,pcm);
  xs::table::DrawFrame f;f.length=frame.length;f.points=frame.points;entry.frames.push_back(f);
 }doc.draw=metadata;return doc;
}
std::vector<uint8_t> saveDraw(Runtime&r){MemoryStream stream;require(r.component->getState(&stream)==kResultOk,"DRAW getState");auto*p=reinterpret_cast<uint8_t*>(stream.getData());return {p,p+stream.getSize()};}
int main(int argc,char**argv){try{
 require(argc==3,"current and CPU rollback DLL required");Module current(argv[1]),rollback(argv[2]);Runtime authored(current),plain(rollback);
 int cases=0;uint64_t stereoValues=0;
 for(int points:{32,64,128,256})for(int sr:{48000,96000})for(int block:{64,512})for(int reader:{0,1,2})for(int morph:{0,1}){
  auto doc=authoredDocument(points,1024,1),legacy=doc;legacy.draw.reset();auto s=stateFor(9,16,1);
  s[xs::oscParam(0,0)]=1;s[xs::oscParam(0,2)]=0;s[xs::oscParam(0,3)]=.37;s[xs::oscParam(0,4)]=reader/2.;s[xs::oscParam(0,5)]=double(morph);s[xs::Width]=0;
  authored.configure(s,sr,block,4,doc);plain.configure(s,sr,block,4,legacy);
  for(int start=0;start<8192;start+=block){authored.process();plain.process();
   require(!std::memcmp(authored.left.data(),plain.left.data(),block*sizeof(float))&&!std::memcmp(authored.right.data(),plain.right.data(),block*sizeof(float)),"DRAW metadata changed canonical USER audio");stereoValues+=2*block;
  }
  auto bytes=saveDraw(authored);xs::State restored;xs::table::Document decoded;
  require(xs::decodeDocument(bytes.data(),bytes.size(),restored,decoded)&&decoded.draw,"Actual DLL lost authored metadata");
  require(decoded.draw->slots[0].frames[0].length==points&&decoded.draw->slots[0].frames[0].points==doc.draw->slots[0].frames[0].points&&decoded.slots[0]->playback.pcm==doc.slots[0]->playback.pcm,"Actual DLL changed authored/untouched samples");++cases;
 }
 auto full=authoredDocument(256,256,16);auto bytes=xs::protect::encodeHost(xs::defaults(),full,true);
 require(xs::documentState::u32(bytes.data()+20)==20,"Full DRAW host fixture must use20 chunks");
 MemoryStream stream(bytes.data(),bytes.size());require(authored.component->setState(&stream)==kResultOk,"Actual DLL rejected full20-chunk DRAW/PROTECT state");
 auto saved=saveDraw(authored);xs::State restored;xs::table::Document decoded;bool protect=false;
 require(xs::decodeDocument(saved.data(),saved.size(),restored,decoded)&&xs::protect::readHost(saved,protect)&&protect&&decoded.draw,"Actual DLL full DRAW/PROTECT roundtrip");
 for(int slot=0;slot<16;++slot)require(decoded.slots[slot]->playback.pcm==full.slots[slot]->playback.pcm&&decoded.draw->slots[slot].frames[0].points==full.draw->slots[slot].frames[0].points,"Actual DLL full slots lost data");
 std::cout<<"PASS actual-DLL DRAW: "<<cases<<" exact canonical USER comparisons; "<<stereoValues<<" stereo values; all resolutions/readers/STEP-MORPH; full16-slot20-chunk PROTECT state\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
