#ifdef XSYNTH_WORKER_THREADS
  // ---- Worker-thread candidate, sub-block version (2026-12-06) ----
  // A sub-block of up to 64 event-free samples runs in three steps:
  // 1. the serial prefix of every sample (distortion control, the 4 LFOs, beat,
  //    stereo width) on the calling thread, storing what members read per sample;
  // 2. whole note groups on worker shares, each group rendering all samples:
  //    its part of selectSharedNotes, its member loop and its group suffix,
  //    exactly as next() does them, into per-sample group results;
  // 3. the serial suffix of every sample on the calling thread: groups are
  //    summed in ascending order, then gain and output, as in next().
  // Only one hand-off per sub-block instead of one per sample. When any state
  // couples notes within a sample (LFO feedback routes, topology switches,
  // smooth-steal fades, distortion ramps, voices outside their group) the
  // sub-block falls back to next(), so the output is bit-identical either way.
  struct BlockFrame{float lfo0=0;std::array<float,4> lfo{};int dual=0;bool stereo=false;std::array<float,8> panL{},panR{};};
  struct GroupSample{float value=0,left=0,right=0;bool live=false;};
  static constexpr int MaxBlock=64;
  std::array<BlockFrame,MaxBlock> blockFrames{};
  // [group][sample]: each group writes only its own run of cache lines.
  struct alignas(64) GroupBlock{std::array<GroupSample,MaxBlock> samples{};};
  std::array<GroupBlock,MemberCapacity> blockGroups{};
  GroupRunner*workers=nullptr;
  unsigned long long parallelSamples=0,serialSamples=0,blockHazards=0;
  struct BlockJob{Engine*engine;int count;int groupCount;int shares;std::array<int,MemberCapacity> group,order;std::atomic<int> next{0};};
  // Notes do not cost the same (pitch, routes, sharing), so groups are handed
  // out costliest first (last sub-block's time) to whichever share is free.
  std::array<unsigned long long,MemberCapacity> groupCost{};
  unsigned&faultCounter(){if(workerFaultSink)return *workerFaultSink;return numericalFaults;}
  static void blockShare(void*context,int){auto&j=*static_cast<BlockJob*>(context);
    for(int q;(q=j.next.fetch_add(1,std::memory_order_relaxed))<j.groupCount;){const int g=j.order[q];
      const unsigned long long start=__rdtsc();j.engine->renderGroupBlock(g,j.count);j.engine->groupCost[g]=__rdtsc()-start;}}
  static bool distortionSteady(const distortion::Control&c){
    return !c.live()||(c.drive.remaining==0&&c.mix.remaining==0&&c.placementGain.remaining==0&&c.placementPhase==0&&c.requestedPlace==c.place&&c.fadeRemaining==0&&c.pending==c.mode[c.active]);}
  // Every condition is decided from the state at the start of the sub-block and
  // cannot change inside it without a host event (which ends the sub-block).
  bool blockEligible(BlockJob&job)const{
    if(!workers||!groupLive||groupSize<4||!expandedLive||changed)return false;
    if(topologyRemaining||topologyTailRemaining||topologyPending)return false;
    if((routeDestinations&(LfoModifierMask|LfoFeedbackMask))||lfoRouteCount||lfoModifierFeedbackMayExist||lfoFeedbackMayExist)return false; // LFO2-4 target routes read every voice
    if(!distortionSteady(distortionControl))return false;
    for(const auto&r:retirePool)if(r.count)return false;
    job.groupCount=0;int lastGroup=-1;
    for(int i=0;i<MemberCapacity;++i)if(const auto&v=pool[i];v.active){
      if(i>=poolEnd||v.group<0||v.group!=i/groupSize||!groups[v.group].active)return false;
      if(v.group!=lastGroup)job.group[job.groupCount++]=lastGroup=v.group;
    }
    if(job.groupCount<2)return false;
    for(int g=0;g<MemberCapacity;++g){const auto&group=groups[g];
      if(group.noteShared&&!pool[g*groupSize].active)return false;   // would unshare every group
      if(group.active&&(lastGroup<0||std::find(job.group.begin(),job.group.begin()+job.groupCount,g)==job.group.begin()+job.groupCount))return false;}
    return true;
  }
  // selectSharedNotes() restricted to one group. The global branch that
  // unshares every group cannot trigger inside a sub-block (blockEligible
  // excludes it at the start; inside, a shared leader only stops together with
  // its group); blockHazards counts it if it ever does.
  void selectSharedGroup(int g){
    if(groupSize<2)return;
    auto&group=groups[g];auto&leader=pool[g*groupSize];
    if(!noteSharingEnabled||!liveNoteSharingSafe||topologyRemaining){
      if(g<std::min(groupLimit,renderGroups())&&group.noteShared){
        for(int m=1;m<groupSize;++m)if(pool[g*groupSize+m].active){auto&v=pool[g*groupSize+m];copyNoteState(v,leader);if(group.discreteShared){v.cross=leader.cross;v.mix=leader.mix;v.types=leader.types;v.slope=leader.slope;v.choicesGeneration=leader.choicesGeneration;v.resonanceStrength=leader.resonanceStrength;v.resonanceStep=leader.resonanceStep;}}
        group.noteShared=false;group.discreteShared=false;
      }
      return;
    }
    if(g>=std::min(groupLimit,renderGroups()))return;
    if(group.noteShared&&!leader.active){++blockHazards;return;}
    if(group.sharingDelay){--group.sharingDelay;return;}
    if(!group.active||group.noteShared||!group.noteCoherent)return;
    bool ready=leader.active&&leader.control!=0&&!leader.firstSample;
    for(int m=0;m<groupSize&&ready;++m){const auto&v=pool[g*groupSize+m];ready=v.active&&!v.retiring&&(!v.topology.remaining||sharedDirectionControl)&&(!v.cross.remaining||sharedDiscreteControls)&&(!v.mix.remaining||sharedDiscreteControls)&&!v.types.remaining&&!v.slope.remaining;
      for(int o=0;o<2;++o){ready=ready&&!v.engines[o].remaining;
        if(sharedWaveControls)ready=ready&&!std::memcmp(&v.waves[o],&leader.waves[o],sizeof(v.waves[o]));
        else ready=ready&&!v.waves[o].remaining;}
      if(ready&&sharedDiscreteControls&&m){ready=v.resonanceStrength==leader.resonanceStrength&&v.resonanceStep==leader.resonanceStep&&v.selection==leader.selection&&!std::memcmp(&v.cross,&leader.cross,sizeof(v.cross))&&!std::memcmp(&v.mix,&leader.mix,sizeof(v.mix))&&!std::memcmp(&v.types,&leader.types,sizeof(v.types))&&!std::memcmp(&v.slope,&leader.slope,sizeof(v.slope));if(!ready)XS_DISCRETE_COUNT(5,1);}}
    group.noteShared=ready;group.discreteShared=ready&&sharedDiscreteControls;
  }
  // One note group for every sample of the sub-block: the member loop and group
  // suffix of next(), unchanged except that sums stay in this group's scalars.
  void renderGroupBlock(int g,int count){
    const int first=g*groupSize,last=first+groupSize;
    for(int k=0;k<count;++k){
      const auto&f=blockFrames[k];auto&result=blockGroups[g].samples[k];result.live=false;
      for(int i=first;i<last;++i)pool[i].frame=uint8_t(k+1);
      selectSharedGroup(g);
      float groupOutput=0,groupLeft=0,groupRight=0;std::array<float,MemberCapacity> rendered;BatchMask batchReady;
      const bool stereo=f.stereo;
      for(int i=first;i<last;++i){
        auto &v=pool[i];if(!v.active)continue;
        int group=v.group,member=v.member,members=v.members;Voice*shared=member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;
        if(member==0&&groups[group].noteShared&&groupSize>=4&&!sharedWaveControls&&fullBatchReady(i,v)){
          advanceSharedNote(v);
          renderBatch<4,true>(i,v,rendered.data()+i);
          if(groupSize==8)renderBatch<4,true>(i+4,v,rendered.data()+i+4);
          for(int lane=0;lane<groupSize;++lane){
            const auto&m=pool[i+lane];if(lane&&!m.active)continue;
            const int cnt=lane?m.members:members,pan=lane?m.member:member;
            float weighted=rendered[i+lane];weighted/=cnt;
            groupOutput+=weighted;
            if(stereo){groupLeft+=weighted*f.panL[pan];groupRight+=weighted*f.panR[pan];}
          }
          i+=groupSize-1;continue;
        }
        if(shared&&!batchReady.test(i)&&(member==1||member==5)){
          int available=groupSize-member;
          if(available>=4&&renderBatch<4>(i,*shared,rendered.data()+i))batchReady.set(i,15u);
          else if(available==3&&renderBatch<3>(i,*shared,rendered.data()+i))batchReady.set(i,7u);
        }
        float weighted=batchReady.test(i)?rendered[i]:renderVoice(v,shared);rendered[i]=weighted;
        weighted/=members;groupOutput+=weighted;if(stereo){groupLeft+=weighted*f.panL[member];groupRight+=weighted*f.panR[member];}
      }
      if(!groups[g].active)continue;
      auto &group=groups[g];float value=normalizeGroup(g,groupOutput);
      float left=stereo?normalizeGroup(g,groupLeft):value,right=stereo?normalizeGroup(g,groupRight):value;
      if(group.fault){clearGroup(g);continue;}
      if(group.fade){float t=1-float(group.fade)/transitionSamples;value=group.previous*(1-t)+value*t;left=group.previousLeft*(1-t)+left*t;right=group.previousRight*(1-t)+right*t;--group.fade;}
      group.last=value;group.lastLeft=left;group.lastRight=right;result={value,left,right,true};
      if(group.noteFinished||(group.noteShared&&groupQuiet(g))){clearGroup(g);continue;}
      bool live=false;for(int m=0;m<groupSize;++m)live|=pool[g*groupSize+m].active;
      if(!live)group={};
    }
    for(int i=first;i<last;++i)pool[i].frame=0;
  }
  void attachWorkers(GroupRunner*w){workers=w;}
  unsigned long long parallelSampleCount()const{return parallelSamples;}
  unsigned long long serialSampleCount()const{return serialSamples;}
  unsigned long long blockHazardCount()const{return blockHazards;}
  // Renders up to n (<=64) samples that contain no host event and returns how
  // many it rendered: all n on the parallel path, otherwise 1 through next().
  int nextBlock(float*left,float*right,int n){
    BlockJob job;job.engine=this;
    if(n<2||!blockEligible(job)){next();left[0]=outputLeftValue;right[0]=outputRightValue;++serialSamples;return 1;}
    n=std::min(n,MaxBlock);job.count=n;job.shares=std::min(job.groupCount,workers->shares());
    for(int q=0;q<job.groupCount;++q){int g=job.group[q],p=q;while(p>0&&groupCost[job.order[p-1]]<groupCost[g]){job.order[p]=job.order[p-1];--p;}job.order[p]=g;}
    for(int k=0;k<n;++k){   // serial prefix of next(), minus selectSharedNotes (per group, in step 2)
      batchSaturated=false;
      if(distortionControl.live())distortionControl.advance();
      refreshLfoModifierFeedback();
      lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l); if(beatValid && tempoValid && playing)beat+=tempo/(60*sr);
      advanceWidth();
      auto&f=blockFrames[k];f.lfo0=lfoValue;f.lfo=lfoValues;f.dual=dualControlFrames;
      f.stereo=groupLive&&(state[Width]!=0||panRemaining!=0||panLeft[0]!=1||retiredStereo()||topologyStereo());f.panL=panLeft;f.panR=panRight;
    }
    workers->run(&Engine::blockShare,&job);
    if(unsigned faults=workers->takeFaults())numericalFaults+=faults;
    static const std::array<float,MemberCapacity> noRendered{};
    for(int k=0;k<n;++k){   // serial suffix of next()
      const bool stereo=blockFrames[k].stereo;float out=0,outLeft=0,outRight=0;
      for(int q=0;q<job.groupCount;++q){const auto&r=blockGroups[job.group[q]].samples[k];if(r.live){out+=r.value;outLeft+=r.left;outRight+=r.right;}}
      renderTopologyTransition(out,outLeft,outRight,noRendered);
      if(smoothSteals)renderRetirements(out,outLeft,outRight);
      if(distortionControl.live())distortionControl.finish();
      preLimiterOutput=out*gain;
      preOutputLeft=stereo?outLeft*gain:preLimiterOutput;preOutputRight=stereo?outRight*gain:preLimiterOutput;
      finishOutput();left[k]=outputLeftValue;right[k]=outputRightValue;
    }
    while(poolEnd&&!pool[poolEnd-1].active)--poolEnd;
    parallelSamples+=n;return n;
  }
#else
  // Without the candidate option: the same API, one sample per call through next().
  int nextBlock(float*left,float*right,int){next();left[0]=outputLeftValue;right[0]=outputRightValue;return 1;}
#endif
