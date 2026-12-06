// GPL-2.0-or-later. Optional XSED7 authoring metadata; never used by render.
// Included inside xs::documentState, after contentHash is declared.
inline bool validDrawFrame(const table::DrawFrame&f,const table::Table&t){
  if(f.index>=t.frames||(f.length!=32&&f.length!=64&&f.length!=128&&f.length!=256)||t.length<f.length)return false;
  for(int i=0;i<t.length;++i){double x=double(i)*f.length/t.length;int a=int(x);float blend=float(x-a);
    float expected=((1-blend)*f.points[a]+blend*f.points[(a+1)%f.length])/128.f;
    if(t.pcm[size_t(f.index)*t.length+i]!=expected)return false;
  }return true;
}
inline std::vector<uint8_t> encodeDraw(const table::Document&doc){
  std::vector<uint8_t>p;put(p,1);put(p,0);uint32_t slots=0;
  if(doc.draw)for(int slot=0;slot<int(table::UserSlots);++slot){
    const auto&metadata=doc.draw->slots[slot];if(metadata.frames.empty()||!doc.slots[slot])continue;
    const auto&t=doc.slots[slot]->playback;auto hash=contentHash(t.length,t.frames,t.pcm);
    if(hash!=metadata.hash)continue; // A later ordinary import supersedes authorship.
    // Authoring metadata is optional: frames that no longer match the table
    // (or duplicates) are dropped instead of failing the whole save.
    std::array<bool,256>seen{};std::vector<const table::DrawFrame*>keep;
    for(const auto&f:metadata.frames)if(f.index<256&&!seen[f.index]&&validDrawFrame(f,t)){seen[f.index]=true;keep.push_back(&f);}
    if(keep.empty())continue;
    put(p,slot);p.insert(p.end(),hash.begin(),hash.end());put(p,uint32_t(keep.size()));
    for(const auto*f:keep){put(p,f->index);put(p,f->length);for(int i=0;i<f->length;++i)p.push_back(uint8_t(f->points[i]));}
    ++slots;
  }
  if(!slots)return {};for(int i=0;i<4;++i)p[4+i]=uint8_t(slots>>(8*i));return p;
}
inline bool decodeDraw(const std::vector<uint8_t>&p,table::Document&doc){
  if(p.empty())return true;if(p.size()<8||u32(p.data())!=1||u32(p.data()+4)>16)return false;
  auto data=std::make_shared<table::DrawDocument>();size_t at=8;unsigned used=0;
  for(uint32_t entry=0;entry<u32(p.data()+4);++entry){
    if(p.size()-at<40)return false;uint32_t slot=u32(p.data()+at);at+=4;
    if(slot>=16||(used&(1u<<slot))||!doc.slots[slot])return false;used|=1u<<slot;
    auto&metadata=data->slots[slot];std::copy_n(p.data()+at,32,metadata.hash.begin());at+=32;
    const auto&t=doc.slots[slot]->playback;if(metadata.hash!=contentHash(t.length,t.frames,t.pcm))return false;
    uint32_t frames=u32(p.data()+at);at+=4;if(frames>uint32_t(t.frames))return false;std::array<bool,256>seen{};
    for(uint32_t k=0;k<frames;++k){if(p.size()-at<8)return false;uint32_t index=u32(p.data()+at),length=u32(p.data()+at+4);at+=8;
      if(index>=uint32_t(t.frames)||seen[index]||(length!=32&&length!=64&&length!=128&&length!=256)||p.size()-at<length)return false;
      seen[index]=true;table::DrawFrame f;f.index=uint16_t(index);f.length=uint16_t(length);
      for(uint32_t i=0;i<length;++i){int value=p[at++];f.points[i]=int8_t(value<128?value:value-256);}
      if(!validDrawFrame(f,t))return false;metadata.frames.push_back(f);
    }
  }
  if(at!=p.size())return false;doc.draw=std::move(data);return true;
}
