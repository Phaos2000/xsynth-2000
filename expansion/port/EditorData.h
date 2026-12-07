// GPL-2.0-or-later. XSED7 "\x80EDT" ancillary container: versioned
// sub-chunks of editor/authoring data plus small sound-affecting payloads
// (MRPH). Included inside xs::documentState after DrawMetadata.h.
//
// Payload: u32 version(1), u32 count, then per sub-chunk
//   {char[4] type, u16 version, u16 reserved(0), u32 length, bytes, pad to 4}.
// Shipped versions skip the whole chunk (high bit set). This decoder skips
// unknown or invalid sub-chunks one by one; a malformed frame drops only the
// container, never the patch audio.
//
// Budget: the container never exceeds MaxEditBytes and never pushes the
// document past MaxStateBytes. Essential sub-chunks (sound-affecting) are
// never dropped; optional ones are dropped in priority order and reported.
inline constexpr size_t MaxEditBytes=112*1024;
inline constexpr uint32_t EditVersion=1;
// META: preset name/author/category/tags as UTF-8 JSON (PresetMeta.h). Optional,
// tiny, and kept longer than DRAW when the budget is tight.
inline constexpr size_t MaxMetaChunkBytes=16384; // == presets::MaxMetaBytes
inline constexpr uint16_t MetaChunkVersion=1;    // == presets::MetaChunkVersion
struct EditItem{char type[4];uint16_t version;bool essential;int dropRank;std::vector<uint8_t>payload;};
// What encodeDocument left out to stay inside the budget (for a UI notice).
struct EncodeNotes{std::vector<std::string>dropped;};

// Morph modulator hook. table::Document::morph (added by morph M0) is a
// shared_ptr to an incomplete morph::Set here, so the payload functions are
// found by argument-dependent lookup and defined out of line by M0:
//   namespace xs::morph { std::vector<uint8_t> encodePayload(const Set&);
//     bool decodePayload(const uint8_t*,size_t,uint16_t version,std::shared_ptr<const Set>&); }
// Detected at compile time, so this container lands before M0 and picks MRPH
// up automatically afterwards.
template<class D,class=void> struct HasMorph:std::false_type{};
template<class D> struct HasMorph<D,std::void_t<decltype(std::declval<const D&>().morph)>>:std::true_type{};
inline constexpr uint16_t MorphChunkVersion=1; // == morph::FormatVersion (MRPH v1)
template<class D> void collectMorph(const D&doc,std::vector<EditItem>&items){
  if constexpr(HasMorph<D>::value){if(doc.morph){auto p=encodePayload(*doc.morph);if(!p.empty())items.push_back({{'M','R','P','H'},MorphChunkVersion,true,0,std::move(p)});}}
  else{(void)doc;(void)items;}
}
template<class D> bool restoreMorph(D&doc,uint16_t version,const uint8_t*p,size_t n){
  if constexpr(HasMorph<D>::value){std::remove_cv_t<decltype(doc.morph)> out;if(!decodePayload(p,n,version,out))return false;doc.morph=std::move(out);return true;}
  else{(void)doc;(void)version;(void)p;(void)n;return false;}
}

// ARPS is sound-affecting: four immutable slot patterns, LEARN memory and keep-settings.
template<class D,class=void> struct HasArp:std::false_type{};
template<class D> struct HasArp<D,std::void_t<decltype(std::declval<const D&>().arp)>>:std::true_type{};
inline constexpr uint16_t ArpChunkVersion=1;
template<class D> void collectArp(const D&doc,std::vector<EditItem>&items){
  if constexpr(HasArp<D>::value){if(doc.arp){auto p=encodePayload(*doc.arp);if(!p.empty())items.push_back({{'A','R','P','S'},ArpChunkVersion,true,0,std::move(p)});}}
  else{(void)doc;(void)items;}
}
template<class D> bool restoreArp(D&doc,uint16_t version,const uint8_t*p,size_t n){
  if constexpr(HasArp<D>::value){std::remove_cv_t<decltype(doc.arp)> out;if(!decodePayload(p,n,version,out))return false;doc.arp=std::move(out);return true;}
  else{(void)doc;(void)version;(void)p;(void)n;return false;}
}

// Optional ARPN v1; four length-prefixed UTF-8 labels, in A-D order.
// It is deliberately separate from ARPS v1. Older readers skip ARPN and
// continue to restore exactly the same audio. A bad name never invalidates ARPS.
template<class D,class=void> struct HasArpNames:std::false_type{};
template<class D> struct HasArpNames<D,std::void_t<decltype(std::declval<const D&>().arpNames)>>:std::true_type{};
inline constexpr uint16_t ArpNamesChunkVersion=1;
inline std::vector<uint8_t> encodeArpNames(const table::ArpNames&names){
  if(std::all_of(names.begin(),names.end(),[](const table::ArpName&n){return n.empty();}))return {};
  std::vector<uint8_t>p;
  for(const auto&name:names){auto text=name.text();p.push_back(uint8_t(text.size()));p.insert(p.end(),text.begin(),text.end());}
  return p;
}
inline bool decodeArpNames(const uint8_t*p,size_t n,uint16_t version,table::ArpNames&out){
  if(version!=ArpNamesChunkVersion)return false;
  table::ArpNames trial{};
  size_t at=0;
  for(auto&name:trial){
    if(at>=n)return false;size_t len=p[at++];
    if(len>table::ArpName::MaxBytes||len>n-at||!name.set(std::string(reinterpret_cast<const char*>(p+at),len)))return false;
    at+=len;
  }
  if(at!=n)return false;out=trial;return true;
}
template<class D> void collectArpNames(const D&doc,std::vector<EditItem>&items){
  if constexpr(HasArpNames<D>::value){auto p=encodeArpNames(doc.arpNames);if(!p.empty())items.push_back({{'A','R','P','N'},ArpNamesChunkVersion,false,50,std::move(p)});}
  else{(void)doc;(void)items;}
}
template<class D> void restoreArpNames(D&doc,uint16_t version,const uint8_t*p,size_t n){
  if constexpr(HasArpNames<D>::value){decodeArpNames(p,n,version,doc.arpNames);}
  else{(void)doc;(void)version;(void)p;(void)n;}
}

inline size_t editSize(const std::vector<const EditItem*>&items){size_t n=8;for(auto*i:items)n+=12+((i->payload.size()+3)&~size_t(3));return n;}
// Builds the payload under `budget` bytes; returns {} when nothing is kept.
// Throws only if essential items alone cannot fit (then the save must fail
// rather than silently change the sound).
inline std::vector<uint8_t> encodeEdit(std::vector<EditItem>items,size_t budget,EncodeNotes*notes){
  budget=std::min(budget,MaxEditBytes);
  std::vector<const EditItem*>kept;for(auto&i:items)if(!i.payload.empty())kept.push_back(&i);
  while(!kept.empty()&&editSize(kept)>budget){
    auto worst=kept.end();for(auto it=kept.begin();it!=kept.end();++it)if(!(*it)->essential&&(worst==kept.end()||(*it)->dropRank>(*worst)->dropRank))worst=it;
    if(worst==kept.end())throw std::runtime_error("sound-affecting editor data exceeds state budget");
    if(notes)notes->dropped.emplace_back((*worst)->type,4);kept.erase(worst);
  }
  if(kept.empty())return {};
  std::vector<uint8_t>b;put(b,EditVersion);put(b,uint32_t(kept.size()));
  for(auto*i:kept){b.insert(b.end(),i->type,i->type+4);b.push_back(uint8_t(i->version));b.push_back(uint8_t(i->version>>8));b.push_back(0);b.push_back(0);
    put(b,uint32_t(i->payload.size()));b.insert(b.end(),i->payload.begin(),i->payload.end());while(b.size()%4)b.push_back(0);}
  return b;
}
template<class D> std::vector<EditItem> collectEdit(const D&doc){
  std::vector<EditItem>items;collectMorph(doc,items);collectArp(doc,items);collectArpNames(doc,items);
  if(doc.meta&&!doc.meta->empty()&&doc.meta->size()<=MaxMetaChunkBytes)items.push_back({{'M','E','T','A'},MetaChunkVersion,false,50,std::vector<uint8_t>(doc.meta->begin(),doc.meta->end())});
  // DRAW: optional authoring data, first to go when space runs out.
  if(auto draw=encodeDraw(doc);!draw.empty())items.push_back({{'D','R','A','W'},1,false,100,std::move(draw)});
  return items;
}
// Decodes after all USER tables are resolved (DRAW validates against them).
// Returns false only for a malformed container frame; the caller then
// ignores the container. Invalid sub-chunks are dropped individually.
template<class D> bool decodeEdit(const uint8_t*p,size_t n,D&doc){
  if(n<8||u32(p)!=EditVersion)return false;uint32_t count=u32(p+4);if(count>64)return false;
  size_t at=8;bool drawSeen=false,morphSeen=false,arpSeen=false,metaSeen=false,arpNamesSeen=false;
  for(uint32_t c=0;c<count;++c){
    if(n-at<12)return false;const uint8_t*type=p+at;uint16_t version=uint16_t(p[at+4]|(p[at+5]<<8));size_t len=u32(p+at+8);at+=12;
    if(len>n-at)return false;const uint8_t*q=p+at;
    if(!std::memcmp(type,"DRAW",4)&&version==1&&!drawSeen){drawSeen=true;std::vector<uint8_t>v(q,q+len);if(!decodeDraw(v,doc))doc.draw.reset();}
    else if(!std::memcmp(type,"MRPH",4)&&!morphSeen){morphSeen=true;restoreMorph(doc,version,q,len);}
    else if(!std::memcmp(type,"ARPS",4)&&!arpSeen){arpSeen=true;restoreArp(doc,version,q,len);}
    else if(!std::memcmp(type,"ARPN",4)&&!arpNamesSeen){arpNamesSeen=true;restoreArpNames(doc,version,q,len);}
    else if(!std::memcmp(type,"META",4)&&version==MetaChunkVersion&&!metaSeen){metaSeen=true;
      std::string text(reinterpret_cast<const char*>(q),len);if(len&&len<=MaxMetaChunkBytes&&table::validUtf8(text))doc.meta=std::make_shared<const std::string>(std::move(text));}
    at+=len;while(at%4){if(at>=n||p[at]!=0)return false;++at;}
  }
  return at==n;
}
