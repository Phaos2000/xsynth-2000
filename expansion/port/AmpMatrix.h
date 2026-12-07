// GPL-2.0-or-later. Included inside Engine. Master volume scales the final voice sum.
  struct AmpRoute {double amount;uint8_t source;};
  std::array<AmpRoute,MatrixSlots> ampRoutes{};
  unsigned ampSources=0;
  int ampRouteCount=0;
  bool ampNeedsEvaluation=false;
  bool ampBaseGainPending=false; // an authored coefficient edit was deferred while routed
  static constexpr uint32_t NoRoutedAmpLevel=0xffffffffu;
  uint32_t ampLevelBits=NoRoutedAmpLevel;
  unsigned ampFloatMode=0;

  void clearAmpRoutes(){
    ampNeedsEvaluation=false;
    ampRouteCount=0;ampSources=0;
  }
  void addAmpRoute(int source,double amount){
    if(!matrixSourceAllowed(AmpVolumeDestination,source))return;
    ampRoutes[ampRouteCount++]={amount,uint8_t(source)};
    ampSources|=1u<<source;ampNeedsEvaluation=true;
  }
  void setRoutedAmpLevel(float level){
    uint32_t bits;
    std::memcpy(&bits,&level,sizeof bits);
    if((bits&0x7fffffffu)==0||bits==0x3f800000u){
      gain=bits==0x3f800000u?1.f:0.f;ampLevelBits=bits;return;
    }
    // Comparing bits also distinguishes a subnormal input when DAZ is enabled.
    // MXCSR bits 13..15 and 6 control rounding, flush-to-zero and denormals.
#if defined(__aarch64__) || defined(_M_ARM64)
    const unsigned mode=_MM_GET_ROUNDING_MODE()|_MM_GET_FLUSH_ZERO_MODE();
#else
    const unsigned mode=_mm_getcsr()&0xe040u;
#endif
    if(ampLevelBits==bits&&ampFloatMode==mode)return;
    gain=std::pow(level,float(1/(2*std::log10(2.))));
    ampLevelBits=bits;ampFloatMode=mode;
  }
  void updateRoutedAmp(const std::array<float,6>& values){
    double offset=0;
    for(int i=0;i<ampRouteCount;++i){
      const auto& route=ampRoutes[i];
      const double signal=globalMatrixSignal(route.source,values);
      if(std::isfinite(signal))offset+=route.amount*std::clamp(signal,-1.,1.);
    }
    // Apply the same volume law as the authored knob, including at a zero base.
    // Worker output uses the corresponding frame's existing LFO/ARP snapshot.
    setRoutedAmpLevel(offset==0?p[23]:float(std::clamp(state[23]+offset,0.,1.)));
    ampNeedsEvaluation=(ampSources&globalLfoSources)!=0;
  }
