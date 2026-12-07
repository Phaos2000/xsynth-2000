// GPL-2.0-or-later. Included inside Engine. Width is one global unison panner.
  struct WidthRoute {double amount;uint8_t source;};
  std::array<WidthRoute,MatrixSlots> widthRoutes{};
  unsigned widthSources=0;
  int widthRouteCount=0;
  bool widthNeedsEvaluation=false;

  void clearWidthRoutes(){
    widthNeedsEvaluation|=widthRouteCount!=0;
    widthRouteCount=0;widthSources=0;
  }
  void addWidthRoute(int source,double amount){
    if(!matrixSourceAllowed(UnisonWidthDestination,source))return;
    widthRoutes[widthRouteCount++]={amount,uint8_t(source)};
    widthSources|=1u<<source;widthNeedsEvaluation=true;
  }
  void requestWidthTargets(){
    if(widthRouteCount)widthNeedsEvaluation=true;
    else widthTargets();
  }
  void updateRoutedWidth(){
    // Called after this sample's LFO update, before panning or worker snapshots.
    const bool spread=groupLive&&groupSize>1;
    double offset=0;
    if(spread){
      for(int i=0;i<widthRouteCount;++i){
        const auto& route=widthRoutes[i];
        const double signal=globalMatrixSignal(route.source);
        if(std::isfinite(signal))offset+=route.amount*std::clamp(signal,-1.,1.);
      }
    }
    const double width=offset==0?state[Width]:std::clamp(state[Width]+offset,0.,1.);
    widthTargets(width);
    // Static inputs wake this path from their setters. Only a sounding layout
    // with room to spread needs to resample a moving LFO on each frame.
    widthNeedsEvaluation=spread&&(widthSources&globalLfoSources);
  }
