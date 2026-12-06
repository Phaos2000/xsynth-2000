// GPL-2.0-or-later. XSED7 "\x80EDT" editor-data container: budget, drop
// order, MRPH hook, tolerance, legacy DRW and the 20-chunk limit.
#include "Core.h"
#include "DrawFrame.h"
#include "ProtectState.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
static int assertions=0;
static void check(bool ok,const char*what){++assertions;if(!ok)throw std::runtime_error(what);}
// Stand-in for morph::Set (Morph.h): found by argument-dependent lookup the
// same way the real one is, so this exercises the hook before morph M0 lands.
namespace xs::fakemorph {
struct Set{std::vector<uint8_t>bytes;bool empty()const{return bytes.empty();}};
inline std::vector<uint8_t> encodePayload(const Set&s){return s.bytes;}
inline bool decodePayload(const uint8_t*p,size_t n,uint16_t version,std::shared_ptr<const Set>&out){out.reset();if(version!=1)return false;if(n)out=std::make_shared<const Set>(Set{std::vector<uint8_t>(p,p+n)});return true;}
}
struct MorphDocument:table::Document{std::shared_ptr<const fakemorph::Set>morph;};
static_assert(documentState::HasMorph<MorphDocument>::value);

static table::Document drawn(int slots,int frames,int length){
  table::Document doc;auto meta=std::make_shared<table::DrawDocument>();
  for(int slot=0;slot<slots;++slot){std::vector<float>pcm;std::vector<table::DrawFrame>authored;
    for(int k=0;k<frames;++k){draw::Frame f;f.length=length;draw::stroke(f,0,-.8+slot*.02+k*.001,length-1,.7-slot*.01);auto p=draw::playback(f,256);pcm.insert(pcm.end(),p.begin(),p.end());
      table::DrawFrame a;a.index=uint16_t(k);a.length=uint16_t(length);a.points=f.points;authored.push_back(a);}
    doc.slots[slot]=table::prepareUser(pcm,256,frames,"Drawn");auto&e=meta->slots[slot];e.hash=documentState::contentHash(256,frames,pcm);e.frames=authored;
  }doc.draw=meta;return doc;
}
static std::vector<uint8_t> morphBytes(size_t n){std::vector<uint8_t>b(n);for(size_t i=0;i<n;++i)b[i]=uint8_t(i*7+3);return b;}

int main(){try{
  using namespace documentState;
  // 1. Container roundtrip: MRPH (essential) + DRAW (optional), any order.
  {MorphDocument doc;static_cast<table::Document&>(doc)=drawn(2,2,64);doc.morph=std::make_shared<const fakemorph::Set>(fakemorph::Set{morphBytes(3310)});
   auto items=collectEdit(doc);check(items.size()==2&&!std::memcmp(items[0].type,"MRPH",4)&&items[0].essential&&!std::memcmp(items[1].type,"DRAW",4)&&!items[1].essential,"collect order/kinds");
   EncodeNotes notes;auto p=encodeEdit(items,MaxEditBytes,&notes);check(notes.dropped.empty()&&p.size()%4==0,"fits without drops");
   MorphDocument back;static_cast<table::Document&>(back)=doc;back.draw.reset();
   check(decodeEdit(p.data(),p.size(),back)&&back.morph&&back.morph->bytes==doc.morph->bytes,"MRPH roundtrip byte-exact");
   check(back.draw&&back.draw->slots[1].frames.size()==2&&back.draw->slots[1].frames[1].points==doc.draw->slots[1].frames[1].points,"DRAW roundtrip inside EDT");
   // 2. Budget: DRAW goes first, MRPH never; reported by name.
   EncodeNotes tight;auto small=encodeEdit(collectEdit(doc),8+12+3312,&tight);
   check(tight.dropped.size()==1&&tight.dropped[0]=="DRAW","DRAW dropped and reported");
   MorphDocument b2;static_cast<table::Document&>(b2)=doc;b2.draw.reset();check(decodeEdit(small.data(),small.size(),b2)&&b2.morph&&!b2.draw,"MRPH kept under pressure");
   bool threw=false;try{encodeEdit(collectEdit(doc),1000,nullptr);}catch(const std::runtime_error&){threw=true;}check(threw,"essential data never silently dropped");
   // 3. Tolerance: unknown sub-chunk skipped, unknown MRPH version plays A,
   // bad padding/truncation rejects only the container.
   std::vector<EditItem>extra=collectEdit(doc);extra.insert(extra.begin(),EditItem{{'Z','Z','Z','Z'},9,false,1,{1,2,3}});
   auto withUnknown=encodeEdit(extra,MaxEditBytes,nullptr);MorphDocument b3;static_cast<table::Document&>(b3)=doc;b3.draw.reset();
   check(decodeEdit(withUnknown.data(),withUnknown.size(),b3)&&b3.morph&&b3.draw,"unknown sub-chunk not skipped");
   auto future=p;future[12]=2; // MRPH is the first sub-chunk; bump its version
   MorphDocument b4;static_cast<table::Document&>(b4)=doc;b4.draw.reset();check(decodeEdit(future.data(),future.size(),b4)&&!b4.morph&&b4.draw,"future MRPH must play A, keep DRAW");
   auto truncated=std::vector<uint8_t>(p.begin(),p.end()-4);MorphDocument b5;check(!decodeEdit(truncated.data(),truncated.size(),b5),"truncated container accepted");
   auto badVersion=p;badVersion[0]=2;check(!decodeEdit(badVersion.data(),badVersion.size(),b5),"unknown container version accepted");
  }
  // 4. Whole documents: EDT replaces DRW, chunk count, malformed EDT ignored.
  {auto doc=drawn(1,2,64);auto state=defaults();auto bytes=encodeDocument(state,doc);
   bool hasEdt=false,hasDrw=false;for(size_t i=0;i+4<=bytes.size();++i){if(!std::memcmp(bytes.data()+i,"\x80" "EDT",4))hasEdt=true;if(!std::memcmp(bytes.data()+i,"\x80" "DRW",4))hasDrw=true;}
   check(hasEdt&&!hasDrw&&u32(bytes.data()+20)==4,"EDT chunk written instead of DRW");
   State restored;table::Document assets;check(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&restored==state&&assets.draw&&assets.draw->slots[0].frames.size()==2,"document roundtrip");
   // Corrupt the container frame (its count): audio loads, authorship dropped.
   size_t at=0;for(size_t i=0;i+4<=bytes.size();++i)if(!std::memcmp(bytes.data()+i,"\x80" "EDT",4))at=i;
   auto bad=bytes;bad[at+8+4]=200;check(decodeDocument(bad.data(),bad.size(),restored,assets)&&!assets.draw&&assets.slots[0],"malformed EDT broke the patch");
   // Legacy top-level DRW (saves made before EDT) still restores authorship.
   auto plainDoc=doc;plainDoc.draw.reset();auto legacy=encodeDocument(state,plainDoc);auto drw=encodeDraw(doc);chunk(legacy,"\x80" "DRW",drw);
   uint32_t total=uint32_t(legacy.size()),chunks=u32(legacy.data()+20)+1;for(int i=0;i<4;++i){legacy[12+i]=uint8_t(total>>(i*8));legacy[20+i]=uint8_t(chunks>>(i*8));}
   check(decodeDocument(legacy.data(),legacy.size(),restored,assets)&&assets.draw&&assets.draw->slots[0].frames.size()==2,"legacy DRW not restored");
  }
  // 5. Oversized authoring (16 slots x 32 frames x 256 points ~ 2 MiB of
  // DRAW) is dropped, reported, and the save still succeeds under the cap.
  {auto doc=drawn(16,32,256);EncodeNotes notes;auto bytes=encodeDocument(defaults(),doc,&notes);
   check(notes.dropped.size()==1&&notes.dropped[0]=="DRAW"&&bytes.size()<=table::MaxStateBytes&&u32(bytes.data()+20)==18,"oversized DRAW not dropped cleanly");
   State restored;table::Document assets;check(decodeDocument(bytes.data(),bytes.size(),restored,assets)&&!assets.draw&&assets.slots[15],"oversized document did not load");}
  // 6. Full 16 USER + EDT + host PROTECT = 20 chunks (shipped limit).
  {auto doc=drawn(16,1,32);auto packed=protect::encodeHost(defaults(),doc,true);check(u32(packed.data()+20)==20,"full document exceeds 20 chunks");
   State restored;table::Document assets;bool enabled=false;check(decodeDocument(packed.data(),packed.size(),restored,assets)&&protect::readHost(packed,enabled)&&enabled&&assets.draw,"full EDT/PROTECT document failed");}
  std::cout<<"PASS EDT "<<assertions<<" assertions; MRPH essential, DRAW dropped first and reported, unknown/future sub-chunks tolerated, legacy DRW read, 20-chunk full document\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
