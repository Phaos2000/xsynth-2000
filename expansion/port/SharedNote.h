// GPL-2.0-or-later. Shared note calculation; member signal histories stay local.
  bool noteSharingEnabled=true;
  bool noteSharingNeedsSettle=true;
  bool noteSharingSafe=true;
  bool liveNoteSharingSafe=true;
  bool sharedDirectionControl=false;
  static void copyNoteState(Voice&to,const Voice&from){
    std::copy_n(from.eg,2,to.eg);to.selection=from.selection;to.syncedEg2=from.syncedEg2;if(from.dual.b.types.target>=0)copyFilterControl(to.dual.b,from.dual.b);
    std::copy_n(from.envCurve,2,to.envCurve);to.egLoop=from.egLoop;
    std::copy_n(from.egVelocity,2,to.egVelocity);std::copy_n(from.egPitch,2,to.egPitch);std::copy_n(from.egFilter,2,to.egFilter);
    to.lfoPitch=from.lfoPitch;to.lfoFilter=from.lfoFilter;to.tracking=from.tracking;to.tune=from.tune;to.glideRate=from.glideRate;
    to.mod=from.mod;to.stepTarget=from.stepTarget;to.stepValue=from.stepValue;to.stepDelta=from.stepDelta;to.stepRemaining=from.stepRemaining;
    to.modSmoothing=from.modSmoothing;to.controlDestinations=from.controlDestinations;
    std::copy_n(from.pitchRatio,2,to.pitchRatio);std::copy_n(from.pitchStep,2,to.pitchStep);
    for(int i=0;i<2;++i){std::copy_n(from.envelopeRate[i],3,to.envelopeRate[i]);std::copy_n(from.envelopeStep[i],3,to.envelopeStep[i]);}
    to.hz=from.hz;to.damping=from.damping;to.dampingStep=from.dampingStep;
    to.highG=from.highG;to.highStep=from.highStep;
    to.cachedCutoff=from.cachedCutoff;to.cachedHighCoefficient=from.cachedHighCoefficient;to.cachedDamping=from.cachedDamping;to.cachedCalibration=from.cachedCalibration;to.cachedFilterType=from.cachedFilterType;to.cachedFilterStages=from.cachedFilterStages;
    // Followers use the leader's transition weights while sharing. Materialize
    // those weights before independent processing resumes; never copy phases.
    to.topology=from.topology;
    to.control=from.control;
    to.followAdd=from.followAdd;to.followMul=from.followMul;std::copy_n(from.shapeUsed,2,to.shapeUsed);
  }
  static int topologyDominant(const Voice&v){int result=0;for(int t=1;t<4;++t)if(v.topology.weights[t]>v.topology.weights[result])result=t;return result;}
  void adoptSharedTopology(Voice&v,const Voice&note){
    int target=note.topology.target;
    if(target<0||target==v.topology.target)return;
    int dominant=groups[v.group].topologyDominant;
    v.topologyPhase[target]=v.topology.target<0?std::array<float,2>{v.phase[0],v.phase[1]}:v.topologyPhase[dominant];
    v.topologyWrapped[target]=v.topology.target<0?v.masterWrapped:v.topologyWrapped[dominant];
    v.topology.target=target;
  }
  void unshareNotes(){
    if(groupSize<2)return;
    for(int g=0;g<std::min(groupLimit,renderGroups());++g)if(groups[g].noteShared){
      auto&leader=pool[g*groupSize];
      for(int m=1;m<groupSize;++m)if(pool[g*groupSize+m].active)copyNoteState(pool[g*groupSize+m],leader);
      groups[g].noteShared=false;
    }
  }
  void selectSharedNotes(){
    if(groupSize<2)return;
    if(!noteSharingEnabled||!liveNoteSharingSafe||topologyRemaining){unshareNotes();return;}
    for(int g=0;g<std::min(groupLimit,renderGroups());++g){auto&group=groups[g];auto&leader=pool[g*groupSize];
      // Ordinary events materialize first; a finished shared group is retired
      // after all members render their last sample, preserving this leader.
      if(group.noteShared&&!leader.active){unshareNotes();return;}
      if(group.sharingDelay){--group.sharingDelay;continue;}
      // The existing fade is applied after group summation. It does not
      // make otherwise coherent note controls or member histories independent.
      if(!group.active||group.noteShared||!group.noteCoherent)continue;
      bool ready=leader.active&&leader.control!=0&&!leader.firstSample;
      for(int m=0;m<groupSize&&ready;++m){const auto&v=pool[g*groupSize+m];ready=v.active&&!v.retiring&&(!v.topology.remaining||sharedDirectionControl)&&!v.cross.remaining&&!v.mix.remaining&&!v.types.remaining&&!v.slope.remaining;
        for(int o=0;o<2;++o)ready=ready&&!v.waves[o].remaining&&!v.engines[o].remaining;}
      group.noteShared=ready;
    }
  }
