// GPL-2.0-or-later. Prepared USER data are owned and prepared only off render.
#pragma once
#include "ExpansionParameters.h"
#include "TableReader.h"
#include <algorithm>
#include <memory>
#include <string>
namespace xs { namespace morph { struct Set;
std::vector<uint8_t> encodePayload(const Set&);
bool decodePayload(const uint8_t*p,size_t n,uint16_t version,std::shared_ptr<const Set>&out); }
namespace arp { struct Patch;
std::vector<uint8_t> encodePayload(const Patch&);
bool decodePayload(const uint8_t*p,size_t n,uint16_t version,std::shared_ptr<const Patch>&out); }
namespace table {
constexpr size_t UserSlots=16,MaxCanonicalBytes=8*1024*1024,MaxStateBytes=8519680;
inline bool validUtf8(const std::string&text){
  size_t i=0;while(i<text.size()){uint8_t first=uint8_t(text[i++]);if(!first)return false;if(first<128)continue;int continuation=first>=0xc2&&first<=0xdf?1:first>=0xe0&&first<=0xef?2:first>=0xf0&&first<=0xf4?3:-1;if(continuation<0||text.size()-i<size_t(continuation))return false;
    uint32_t code=first&((1u<<(6-continuation))-1);for(int j=0;j<continuation;++j){uint8_t b=uint8_t(text[i++]);if((b&0xc0)!=0x80)return false;code=(code<<6)|(b&63);}if((continuation==1&&code<128)||(continuation==2&&code<2048)||(continuation==3&&code<65536)||(code>=0xd800&&code<=0xdfff)||code>0x10ffff)return false;
  }return true;
}
// Optional, non-audible ARP slot labels. Fixed byte storage avoids adding
// heap ownership to the document's immutable audio-thread view.
struct ArpName {
  static constexpr size_t MaxCharacters=24,MaxBytes=MaxCharacters*4;
  bool set(const std::string&text){
    if(text.size()>MaxBytes||!validUtf8(text))return false;
    size_t characters=0;
    for(size_t i=0;i<text.size();++i){
      const auto b=uint8_t(text[i]);
      if(b<32||b==127||(b==0xc2&&i+1<text.size()&&uint8_t(text[i+1])>=0x80&&uint8_t(text[i+1])<=0x9f))return false;
      if((b&0xc0)!=0x80)++characters;
    }
    if(characters>MaxCharacters)return false;
    bytes.fill(0);std::copy(text.begin(),text.end(),bytes.begin());size=uint8_t(text.size());return true;
  }
  bool empty()const{return size==0;}
  std::string text()const{return {bytes.data(),size};}
private:
  std::array<char,MaxBytes>bytes{};
  uint8_t size=0;
};
using ArpNames=std::array<ArpName,4>;
// An unnamed imported/legacy slot has an identity, not an invented name.
inline std::string arpSlotLabel(const ArpNames&names,int slot){
  if(slot<0||slot>=int(names.size()))return "SLOT";
  return names[slot].empty()?std::string("SLOT ")+char('A'+slot):names[slot].text();
}
struct UserTable {
  Table playback;
  std::string name;
  uint32_t sourceRate=0,transforms=0;
};
// Optional authoring metadata. The audio reader continues to consume only the
// unchanged FLOAT32 playback tables; the immutable metadata is owned off RT.
struct DrawFrame {uint16_t index=0,length=256;std::array<int8_t,256> points{};};
struct DrawSlot {std::array<uint8_t,32> hash{};std::vector<DrawFrame> frames;};
struct DrawDocument {std::array<DrawSlot,UserSlots> slots{};};
struct Document {
  std::array<std::shared_ptr<const UserTable>,UserSlots> slots{};
  std::shared_ptr<const DrawDocument> draw;
  std::array<uint8_t,MatrixSlots> matrixTargets{}; // LFO modifier / global ARP or DIST destination per slot (0 = parameter route)
  // Preset metadata (PresetMeta.h): UTF-8 JSON saved as the EDT "META" sub-chunk.
  // Editor-only, never read by the audio path; null when the document has none.
  std::shared_ptr<const std::string> meta;
  std::shared_ptr<const morph::Set> morph; // MRPH sub-chunk (EDT container); null = no morph
  std::shared_ptr<const arp::Patch> arp; // ARPS sub-chunk; null = default slots and user chords
  ArpNames arpNames{}; // optional ARPN (v1); ARPS and audio remain unchanged
};
const Bank& factoryBank(); // Constructed before audio starts; never lazy-called by render.
// positions: optional ADAPTIVE FRAMES map (see Table::positions); empty = even.
std::shared_ptr<const UserTable> prepareUser(std::vector<float> samples,int length,int frames,std::string name,uint32_t sourceRate=0,uint32_t transforms=0,std::vector<float> positions={});
// The map is valid when empty, or one entry per frame (2+ frames), 0 first, 1 last, strictly increasing.
inline bool validPositions(const std::vector<float>&q,int frames){if(q.empty())return true;if(frames<2||q.size()!=size_t(frames)||q.front()!=0||q.back()!=1)return false;
  for(size_t i=1;i<q.size();++i)if(!(q[i]>q[i-1]))return false;return true;}
}} // namespace xs::table
