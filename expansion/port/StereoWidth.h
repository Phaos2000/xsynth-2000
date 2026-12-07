// GPL-2.0-or-later. Included inside Engine. Parameter-driven, never signal-driven.
  std::array<float,8> panLeft=[] {std::array<float,8>a{};a.fill(1);return a;}(),panRight=panLeft;
  std::array<float,8> panTargetLeft=panLeft,panTargetRight=panLeft,panStepLeft{},panStepRight{};
  float cachedWidth=-1,preOutputLeft=0,preOutputRight=0,outputLeftValue=0,outputRightValue=0;
  int cachedPanCount=-1,panRemaining=0;
  bool widthStereoRequested=false;
  void widthTargets(){widthTargets(state[Width]);}
  void widthTargets(double normalized){
    widthStereoRequested=normalized!=0;
    int count=groupLive?std::max(1,groupSize):1;float width=float(normalized);
    if(width==cachedWidth&&count==cachedPanCount)return;
    cachedWidth=width;cachedPanCount=count;panRemaining=transitionSamples;
    panTargetLeft.fill(1);panTargetRight.fill(1);
    for(int m=0;m<count/2;++m){
      const float position=float(2*m-(count-1))/(count-1);
      const float p=width*position;
      const int mirror=count-1-m;
      // The other member has exactly the opposite position. Center stays 1/1.
      panTargetLeft[m]=panTargetRight[mirror]=std::sqrt(1-p);
      panTargetRight[m]=panTargetLeft[mirror]=std::sqrt(1+p);
    }
    for(int m=0;m<8;++m){
      panStepLeft[m]=(panTargetLeft[m]-panLeft[m])/panRemaining;panStepRight[m]=(panTargetRight[m]-panRight[m])/panRemaining;
    }
  }
  void advanceWidth(){if(dualControlFrames>0)--dualControlFrames;if(panRemaining){for(int m=0;m<8;++m){panLeft[m]+=panStepLeft[m];panRight[m]+=panStepRight[m];}if(!--panRemaining){panLeft=panTargetLeft;panRight=panTargetRight;}}}
  void resetWidth(){panLeft.fill(1);panRight=panTargetLeft=panTargetRight=panLeft;panStepLeft.fill(0);panStepRight.fill(0);cachedWidth=-1;cachedPanCount=-1;panRemaining=0;widthStereoRequested=false;preOutputLeft=preOutputRight=outputLeftValue=outputRightValue=0;}
