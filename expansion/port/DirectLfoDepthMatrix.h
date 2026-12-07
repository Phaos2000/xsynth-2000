// GPL-2.0-or-later. Included inside Engine after the note and route types are declared.
  struct DirectDepthRoute {float amount;uint8_t source,sumIndex;};
  std::array<DirectDepthRoute,MatrixSlots> directDepthRoutes{};
  unsigned directDepthRouteMask=0;
  int directDepthRouteCount=0;
  void addDirectDepthRoute(int source,int destination,float amount){
    const int lane=destination-Lfo2PitchDepthDestination;
    const bool continuous=(source>=1&&source<=3)||source>=11;
    directDepthRoutes[directDepthRouteCount++]={amount,uint8_t(source),uint8_t(lane+(continuous?DirectDepthCount:0))};
    directDepthRouteMask|=1u<<lane;
  }
  float frameRouteSource(const Voice&v,int source,float firstLfo)const{
    return source==1?firstLfo:source>=11?XS_LFOV(v,source-10):routeSource(v,source);
  }
  bool advanceDirectDepths(Voice&v,float firstLfo){
    std::array<float,2*DirectDepthCount> sums{};
    for(int i=0;i<directDepthRouteCount;++i){
      const auto&r=directDepthRoutes[i];
      sums[r.sumIndex]+=frameRouteSource(v,r.source,firstLfo)*r.amount;
    }
    const unsigned previouslyAltered=v.depthAltered;
    const unsigned requested=directDepthRouteMask|v.depthPending;
    v.depthPending=static_cast<unsigned char>(directDepthRouteMask);
    v.depthAltered=0;
    for(int lane=0;lane<DirectDepthCount;++lane){
      const unsigned bit=1u<<lane;
      if(!(requested&bit))continue;
      auto&motion=v.depthMotion[lane];
      motion.advance(sums[DirectDepthCount+lane],sums[lane]);
      if(motion.active())v.depthPending|=bit;
      const float base=float(state[directLfoDepthParameter(Lfo2PitchDepthDestination+lane)]);
      if(motion.offset!=0&&std::clamp(base+motion.offset,0.f,1.f)!=base)v.depthAltered|=bit;
    }
    // Recalculate once on returning to the unmodulated filter, too.
    return ((previouslyAltered|v.depthAltered)&FilterDepthBits)!=0;
  }
  template<int Field> float addDirectLfoDepths(const Voice&v,float sum)const{
    static_assert(Field==1||Field==2);
    if(v.depthAltered&(Field==1?PitchDepthBits:FilterDepthBits)){
      for(int l=1;l<4;++l){
        const int lane=(l-1)*2+Field-1;
        const float base=float(state[lfoParam(l,Field)]);
        sum+=XS_LFOV(v,l)*std::clamp(base+v.depthMotion[lane].offset,0.f,1.f);
      }
    }else{
      for(int l=1;l<4;++l)sum+=XS_LFOV(v,l)*float(state[lfoParam(l,Field)]);
    }
    return sum;
  }
