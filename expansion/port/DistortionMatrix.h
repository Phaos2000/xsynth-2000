// GPL-2.0-or-later. Included inside Engine. Global control, no per-voice state.
  struct DistortionRoute { double amount; uint8_t source,target; };
  std::array<DistortionRoute,MatrixSlots> distortionRoutes{};
  int distortionRouteCount=0;
  unsigned distortionSources=0;
  bool distortionNeedsEvaluation=false;

  void clearDistortionRoutes(){
    if(distortionRouteCount)distortionNeedsEvaluation=true; // restore base after the last route is removed
    distortionRouteCount=0;distortionSources=0;
  }
  void addDistortionRoute(int source,int destination,double amount){
    if(!distortionMatrixSourceAllowed(source))return;
    distortionRoutes[distortionRouteCount++]={amount,uint8_t(source),uint8_t(destination-DistMixDestination)};
    distortionSources|=1u<<source;distortionNeedsEvaluation=true;
  }
  static constexpr unsigned globalLfoSources=(1u<<1)|(1u<<11)|(1u<<12)|(1u<<13);
  double globalMatrixSignal(int source,const std::array<float,6>& values)const{
    return source==1?values[0]:source>=11?values[source-10]:
      source==6?state[31]:source==7?state[Pressure]:source==8?state[30]*2-1:1.;
  }
  double globalMatrixSignal(int source)const{return globalMatrixSignal(source,lfoValues);}
  void requestDistortionEdit(){
    if(!distortionRouteCount&&!distortionNeedsEvaluation){requestDistortion();return;}
    distortionControl.requestMode(discrete(DistMode,state[DistMode]),discrete(DistPlace,state[DistPlace]),
                                  discrete(DistLaw,state[DistLaw]),discrete(DistQuality,state[DistQuality]));
    distortionNeedsEvaluation=true; // coalesce same-sample edits and apply the final base plus matrix
  }
  void updateRoutedDistortion(){
    std::array<double,3> offset{};
    for(int i=0;i<distortionRouteCount;++i){
      const auto& route=distortionRoutes[i];
      // DIST advances before the four LFOs. Current ARP and MIDI events have
      // already been applied; LFOs are the previous rendered sample's values.
      const double signal=globalMatrixSignal(route.source);
      if(std::isfinite(signal))offset[route.target]+=route.amount*std::clamp(signal,-1.,1.);
    }
    auto apply=[&](int destination,double base,double range){
      const double amount=offset[destination-DistMixDestination];
      return amount==0?base:std::clamp(base+range*amount,0.,range);
    };
    // Matrix depth is relative to full visible knob travel, including the
    // 0..200% compound Drive. Keep both underlying host parameters intact.
    distortionControl.requestLevels(apply(DistDriveDestination,effectiveDrive(state),2.),
                                    apply(DistMixDestination,state[DistMix],1.),
                                    apply(DistOutputDestination,state[DistOutput],1.));
    // Static inputs wake this path on edits. LFO routes need the next sample.
    distortionNeedsEvaluation=(distortionSources&globalLfoSources)!=0;
  }
