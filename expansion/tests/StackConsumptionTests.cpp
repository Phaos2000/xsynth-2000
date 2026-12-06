// GPL-2.0-or-later. Literal previous frame dispatcher versus whole-stack consumption.
#include "Core.h"
#include <iostream>
#include <memory>
#include <cstdlib>
static bool rendering=false;static size_t allocations=0;
void* operator new(size_t n){if(rendering)++allocations;if(void*p=std::malloc(n))return p;throw std::bad_alloc();}
void operator delete(void*p)noexcept{std::free(p);}void operator delete(void*p,size_t)noexcept{std::free(p);}
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
namespace xs{struct DspValidationProbe : Engine{
// Frozen dcc selection/scalar paths preserve the old fade exclusion independently.
  void selectSharedNotes(){
    if(groupSize<2)return;
    if(!noteSharingEnabled||!liveNoteSharingSafe||topologyRemaining){unshareNotes();return;}
    for(int g=0;g<std::min(groupLimit,renderGroups());++g){auto&group=groups[g];auto&leader=pool[g*groupSize];
      // Ordinary events materialize first; a finished shared group is retired
      // after all members render their last sample, preserving this leader.
      if(group.noteShared&&!leader.active){unshareNotes();return;}
      if(group.sharingDelay){--group.sharingDelay;continue;}
      if(!group.active||group.noteShared||!group.noteCoherent||group.fade)continue;
      bool ready=leader.active&&leader.control!=0&&!leader.firstSample;
      for(int m=0;m<groupSize&&ready;++m){const auto&v=pool[g*groupSize+m];ready=v.active&&!v.retiring&&(!v.topology.remaining||sharedDirectionControl)&&!v.cross.remaining&&!v.mix.remaining&&!v.types.remaining&&!v.slope.remaining;
        for(int o=0;o<2;++o)ready=ready&&!v.waves[o].remaining&&!v.engines[o].remaining;}
      group.noteShared=ready;
    }
  }
  float nextScalar() {
    batchSaturated=false;
    if(!expandedLive&&!expanded&&!forceExpanded){if(changed)prepare();lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l);if(beatValid&&tempoValid&&playing)beat+=tempo/(60*sr);LegacyEngine::next();preLimiterOutput=preOutputLeft=preOutputRight=lastOutputBeforeClamp;return finishOutput();}
    if(!expandedLive){
      auto c=continuity();expandedLive=true;
      if(c.active&&pool[0].active){if(pool[0].group>=0)groups[pool[0].group].noteCoherent=false;auto &v=pool[0];v.firstSample=false;std::copy_n(c.oscillator,2,v.phase);std::copy_n(c.highFilter,4,v.highFilter);v.highG=c.coefficient;v.damping=c.damping;v.resonanceStrength=c.strength;
        for(int e=0;e<2;++e){v.eg[e].value=v.eg[e].start=c.env[e];v.eg[e].stage=c.stage[e];v.eg[e].progress=0;}
        lfoPos=c.lfo;lfoPhaseAccumulator=c.lfo;
        v.cross.reset(0);v.mix.reset(0);v.types.reset(0);v.slope.reset(forceExpanded?previousSlope:state[28]>=.5);
        int topology=forceExpanded?previousSync:state[27]>=.5;v.topology.reset(topology);v.topologyPhase[topology]={v.phase[0],v.phase[1]};v.topologyWrapped[topology]=v.masterWrapped;
        if(voiceMode==2)for(int n=21;n<=96;++n)if(held[n]&&n!=v.note){
          for(int i=1;i<voiceLimit;++i)if(!pool[i].active){trigger(pool[i],n,velocities[n],false,-1);pool[i].audibility=0;break;}
        }
      }
    }
    if(changed)prepare();
    lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l); if(beatValid && tempoValid && playing)beat+=tempo/(60*sr);
    selectSharedNotes();
    advanceWidth();
    const bool stereo=groupLive&&(state[Width]!=0||panRemaining!=0||panLeft[0]!=1||retiredStereo()||topologyStereo());
    float out=0,outLeft=0,outRight=0;std::array<float,MemberCapacity> groupOutput,groupLeft,groupRight,rendered;
#ifdef XSYNTH_POISON_SCRATCH
    auto poison=std::numeric_limits<float>::quiet_NaN();groupOutput.fill(poison);groupLeft.fill(poison);groupRight.fill(poison);rendered.fill(poison);
#endif
    const int end=renderEnd(),groupEnd=renderGroups();
    // Prepare every retained member before any packed read of the group.
    // Scalar rendering previously updated each member immediately before use.
    if(topologyTailRemaining)for(int i=0;i<end;++i)if(pool[i].active&&topologyRetainedOld[i]>=0)
      pool[i].detunePosition=topologyPositionFrom[i]+(topologyPositionTo[i]-topologyPositionFrom[i])*topologyProgress();
    // Clear only accumulator fields that this frame consumes. Four-float
    // stores stay inside the fixed pool (capacity is a multiple of16).
    if(groupLive){auto zero=_mm_setzero_ps();for(int g=0;g<groupEnd;g+=4){_mm_storeu_ps(groupOutput.data()+g,zero);if(stereo){_mm_storeu_ps(groupLeft.data()+g,zero);_mm_storeu_ps(groupRight.data()+g,zero);}}}
    // Every live member writes rendered[] before use; only a topology handoff
    // can read retained members outside the current live range.
    if(topologyTailRemaining)rendered.fill(0.f);
    for(int i=0;i<end;++i) {
      auto &v=pool[i];if(!v.active)continue;
      int group=v.group,member=v.member,members=v.members;Voice*shared=group>=0&&member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;float weighted=renderVoice(v,shared);rendered[i]=weighted;
      if(group>=0){weighted/=members;groupOutput[group]+=weighted;if(stereo){groupLeft[group]+=weighted*panLeft[member];groupRight[group]+=weighted*panRight[member];}}
      else {out+=weighted;outLeft+=weighted;outRight+=weighted;}
    }
    if(groupLive)for(int g=0;g<groupEnd;++g)if(groups[g].active){
      auto &group=groups[g];float value=normalizeGroup(g,groupOutput[g]);
      float left=stereo?normalizeGroup(g,groupLeft[g]):value,right=stereo?normalizeGroup(g,groupRight[g]):value;
      if(group.fault){clearGroup(g);continue;}
      if(group.fade){float t=1-float(group.fade)/transitionSamples;value=group.previous*(1-t)+value*t;left=group.previousLeft*(1-t)+left*t;right=group.previousRight*(1-t)+right*t;--group.fade;}
      group.last=value;group.lastLeft=left;group.lastRight=right;out+=value;outLeft+=left;outRight+=right;
      if(group.noteFinished){clearGroup(g);continue;}
      bool live=false;for(int m=0;m<groupSize;++m)live|=pool[g*groupSize+m].active;
      if(!live)group={};
    }
    while(poolEnd&&!pool[poolEnd-1].active)--poolEnd;
    renderTopologyTransition(out,outLeft,outRight,rendered);
    if(smoothSteals)renderRetirements(out,outLeft,outRight);
    preLimiterOutput=out*gain;
    preOutputLeft=stereo?outLeft*gain:preLimiterOutput;preOutputRight=stereo?outRight*gain:preLimiterOutput;
    if(topologyRemaining){float t=1-float(topologyRemaining)/transitionSamples;preLimiterOutput=topologyFrom*(1-t)+preLimiterOutput*t;preOutputLeft=topologyFromLeft*(1-t)+preOutputLeft*t;preOutputRight=topologyFromRight*(1-t)+preOutputRight*t;if(!--topologyRemaining&&topologyPending)changed=true;}
    return finishOutput();
  }

// Literal checkpoint 45 frame dispatcher and checkpoint 576 HOLD kernel.
// Independent oracle for closure/loop lowering and whole-stack consumption.
  template<int N,bool Ready=false> bool originalHoldDirectionBatch(int first,Voice&note,float*output){
    // Shared direction changes retain per-member histories; other mode blends stay scalar.
    // A ready, inactive table head carrying the current generation has fully
    // accepted that generation's immutable selection. No field-by-field
    // selection comparison or follower mode comparison is needed per sample.
    if constexpr(!Ready){if(!note.active)return false;for(int o=0;o<2;++o)if(sourceKind[o]&&!sourceSelection[o].data)return false;}
    int path=note.topology.target;if constexpr(!Ready){if(path<0||note.types.target<0||note.slope.target<0||note.mix.target<0)return false;}
    Voice*v[N];table::Oscillator::Head*head[2][N];PreparedVoice prepared[N];
    for(int i=0;i<N;++i){v[i]=&pool[first+i];auto&m=*v[i];if constexpr(!Ready){if(!m.active||m.group!=note.group)return false;}
      for(int o=0;o<2;++o){auto&r=m.tables[o];if constexpr(!Ready){if(!r.ready||r.active||m.tableGeneration[o]!=sourceSelectionGeneration)return false;}head[o][i]=&r.current;}
    }
    for(int i=0;i<N;++i)if(v[i]!=&note){adoptSharedTopology(*v[i],note);v[i]->resonanceStrength=note.resonanceStrength;v[i]->resonanceStep=note.resonanceStep;}
    float env1=groups[note.group].envelopeValue[0],env2=groups[note.group].envelopeValue[1];
    float depth=std::clamp(float(state[XDepth])+note.mod[6],0.f,1.f),fm=8*depth*note.cross.weights[1],pm=4*depth*note.cross.weights[2];
    float lfoDepth=std::max(0.f,1+note.mod[11]);float directPitch=lfoValue*lfoDepth*note.lfoPitch;for(int l=1;l<4;++l)directPitch+=lfoValues[l]*float(state[lfoParam(l,1)]);
    float ratio=std::max(0.f,1+directPitch),shape[2]={std::clamp(p[1]+note.mod[1],0.f,1.f),std::clamp(p[3]+note.mod[4],0.f,1.f)};
    float balance=std::clamp(p[7]+note.mod[7],0.f,1.f),spread=50*std::clamp(float(state[Detune])+note.mod[41],0.f,1.f);
    alignas(16)float detune[4]{};
    for(int i=0;i<N;++i){auto&m=*v[i];if(m.renderedSamples!=UINT32_MAX)++m.renderedSamples;detune[i]=1;
      if(m.members>1||m.detunePosition!=0){m.spread+=(spread-m.spread)/transitionSamples;if(m.spread!=m.cachedSpread||m.detunePosition!=m.cachedDetunePosition){m.cachedSpread=m.spread;m.cachedDetunePosition=m.detunePosition;m.cachedDetuneRatio=std::exp2(m.detunePosition*m.spread/2400.f);}detune[i]=m.cachedDetuneRatio;}
    }
    auto lanes=_mm_load_ps(detune);
    auto hz1=_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[0]),lanes),_mm_set1_ps(ratio));
    auto hz2=_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(note.hz*note.pitchRatio[1]),lanes),_mm_set1_ps(std::max(0.f,1+env1*note.egPitch[0]))),_mm_set1_ps(std::max(0.f,1+env2*note.egPitch[1]))),_mm_set1_ps(ratio));
    float position[2]={std::clamp(float(state[oscParam(0,3)])+note.mod[42],0.f,1.f),std::clamp(float(state[oscParam(1,3)])+note.mod[43],0.f,1.f)};
    table::HoldBatch::Plan<N> plans[2]={table::HoldBatch::prepare<N>(head[0],hz1,position[0],sr),table::HoldBatch::prepare<N>(head[1],hz2,position[1],sr)};
    auto one=_mm_set1_ps(1.f),zero=_mm_setzero_ps();
    __m128 totalA=zero,totalB=zero;
    auto renderPath=[&](int path,float weight){
    bool wa[N]{},wb[N]{};__m128 a,b;bool sync=path%2!=0,reversed=path/2!=0,skipB=sourceKind[1]!=0&&balance==0&&fm==0&&pm==0&&!sync;
    if(!reversed){a=table::HoldBatch::readCycle<N>(plans[0],path,wa);
      if(sync)for(int i=0;i<N;++i)if(wa[i]){v[i]->tables[1].sync(path);}
      b=table::HoldBatch::readCycle<N>(plans[1],path,wb,skipB);
    }else{if(sync)for(int i=0;i<N;++i)if(v[i]->topologyWrapped[path]){v[i]->tables[1].sync(path);}
      b=table::HoldBatch::readCycle<N>(plans[1],path,wb,skipB);
      a=table::HoldBatch::readCycle<N>(plans[0],path,wa);
    }

      totalA=_mm_add_ps(totalA,_mm_mul_ps(_mm_set1_ps(weight),a));
      totalB=_mm_add_ps(totalB,_mm_mul_ps(_mm_set1_ps(weight),b));
      for(int i=0;i<N;++i){auto&m=*v[i];for(int o=0;o<2;++o)m.topologyPhase[path][o]=float(head[o][i]->phase[path]);m.topologyWrapped[path]=wa[i];}
    };
    if(note.topology.remaining){for(int t=0;t<4;++t)if(note.topology.weights[t]!=0)renderPath(t,note.topology.weights[t]);}
    else renderPath(note.topology.target,1);
    __m128 a=totalA,b=totalB;
    for(int i=0;i<N;++i){std::copy_n(v[i]->topologyPhase[note.topology.target].data(),2,v[i]->phase);v[i]->masterWrapped=v[i]->topologyWrapped[note.topology.target];}
    a=_mm_mul_ps(a,_mm_set1_ps(std::clamp(1+note.mod[2],0.f,2.f)));b=_mm_mul_ps(b,_mm_set1_ps(std::clamp(1+note.mod[5],0.f,2.f)));
    __m128 input;
    switch(note.mix.target){
      case 0:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));break;
      case 1:input=_mm_mul_ps(_mm_set1_ps(.5f),_mm_add_ps(_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*(1-balance))),a),_mm_mul_ps(_mm_set1_ps(std::min(1.f,2*balance)),b)));break;
      case 2:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),b));break;
      case 3:input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_mul_ps(_mm_mul_ps(_mm_set1_ps(balance),a),_mm_add_ps(b,one)),_mm_set1_ps(.5f)));break;
      case 4:{auto sign=_mm_xor_ps(_mm_cmpge_ps(a,zero),_mm_cmpge_ps(b,zero));auto wave=table::MemberTableBatch::select(sign,one,_mm_set1_ps(-1.f));input=_mm_add_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),wave));break;}
      default:input=_mm_sub_ps(_mm_mul_ps(_mm_set1_ps(1-balance),a),_mm_mul_ps(_mm_set1_ps(balance),b));
    }
    alignas(16)float mixed[4];_mm_store_ps(mixed,input);
    for(int i=0;i<N;++i){v[i]->firstSample=false;prepared[i]={mixed[i],env1};}
    float filtered[N];filterBatch<N>(v,prepared,note,filtered);
    for(int i=0;i<N;++i)output[i]=finishVoice(*v[i],filtered[i]*env1,note);
    return true;
  }

  template<int N,bool Ready=false> bool renderBatch(int first,Voice&note,float*output){
    if(!sharedDirectionControl)return renderStableBatch<N,Ready>(first,note,output);
    bool hold=sourceKind[0]&&sourceKind[1]&&note.tables[0].current.selection.sample==table::Sample::Hold&&note.tables[1].current.selection.sample==table::Sample::Hold;
    bool neutral=std::clamp(float(state[XDepth])+note.mod[6],0.f,1.f)==0||(note.cross.weights[1]==0&&note.cross.weights[2]==0);
    return hold&&neutral?originalHoldDirectionBatch<N,Ready>(first,note,output):renderDirectionBatch<N,Ready>(first,note,output);
  }

  float next() {
    if(!groupLive||groupSize<4)return nextScalar();
    batchSaturated=false;
    if(!expandedLive&&!expanded&&!forceExpanded){if(changed)prepare();lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l);if(beatValid&&tempoValid&&playing)beat+=tempo/(60*sr);LegacyEngine::next();preLimiterOutput=preOutputLeft=preOutputRight=lastOutputBeforeClamp;return finishOutput();}
    if(!expandedLive){
      auto c=continuity();expandedLive=true;
      if(c.active&&pool[0].active){if(pool[0].group>=0)groups[pool[0].group].noteCoherent=false;auto &v=pool[0];v.firstSample=false;std::copy_n(c.oscillator,2,v.phase);std::copy_n(c.highFilter,4,v.highFilter);v.highG=c.coefficient;v.damping=c.damping;v.resonanceStrength=c.strength;
        for(int e=0;e<2;++e){v.eg[e].value=v.eg[e].start=c.env[e];v.eg[e].stage=c.stage[e];v.eg[e].progress=0;}
        lfoPos=c.lfo;lfoPhaseAccumulator=c.lfo;
        v.cross.reset(0);v.mix.reset(0);v.types.reset(0);v.slope.reset(forceExpanded?previousSlope:state[28]>=.5);
        int topology=forceExpanded?previousSync:state[27]>=.5;v.topology.reset(topology);v.topologyPhase[topology]={v.phase[0],v.phase[1]};v.topologyWrapped[topology]=v.masterWrapped;
        if(voiceMode==2)for(int n=21;n<=96;++n)if(held[n]&&n!=v.note){
          for(int i=1;i<voiceLimit;++i)if(!pool[i].active){trigger(pool[i],n,velocities[n],false,-1);pool[i].audibility=0;break;}
        }
      }
    }
    if(changed)prepare();
    lfoValue=lfoValues[0]=lfo();for(int l=1;l<4;++l)lfoValues[l]=lfo(l); if(beatValid && tempoValid && playing)beat+=tempo/(60*sr);
    selectSharedNotes();
    advanceWidth();
    const bool stereo=groupLive&&(state[Width]!=0||panRemaining!=0||panLeft[0]!=1||retiredStereo()||topologyStereo());
    float out=0,outLeft=0,outRight=0;std::array<float,MemberCapacity> groupOutput,groupLeft,groupRight,rendered;
#ifdef XSYNTH_POISON_SCRATCH
    auto poison=std::numeric_limits<float>::quiet_NaN();groupOutput.fill(poison);groupLeft.fill(poison);groupRight.fill(poison);rendered.fill(poison);
#endif
    const int end=renderEnd(),groupEnd=renderGroups();
    // Prepare every retained member before any packed read of the group.
    // Scalar rendering previously updated each member immediately before use.
    if(topologyTailRemaining)for(int i=0;i<end;++i)if(pool[i].active&&topologyRetainedOld[i]>=0)
      pool[i].detunePosition=topologyPositionFrom[i]+(topologyPositionTo[i]-topologyPositionFrom[i])*topologyProgress();
    // Clear only accumulator fields that this frame consumes. Four-float
    // stores stay inside the fixed pool (capacity is a multiple of16).
    if(groupLive){auto zero=_mm_setzero_ps();for(int g=0;g<groupEnd;g+=4){_mm_storeu_ps(groupOutput.data()+g,zero);if(stereo){_mm_storeu_ps(groupLeft.data()+g,zero);_mm_storeu_ps(groupRight.data()+g,zero);}}}
    // Every live member writes rendered[] before use; only a topology handoff
    // can read retained members outside the current live range.
    if(topologyTailRemaining)rendered.fill(0.f);
    BatchMask batchReady;
    for(int i=0;i<end;++i) {
      auto &v=pool[i];if(!v.active)continue;
      int group=v.group,member=v.member,members=v.members;Voice*shared=group>=0&&member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;
      if(group>=0&&member==0&&groups[group].noteShared&&groupSize>=4&&fullBatchReady(i,v)){
        advanceSharedNote(v);
        renderBatch<4,true>(i,v,rendered.data()+i);
        if(groupSize==8)renderBatch<4,true>(i+4,v,rendered.data()+i+4);
        batchReady.set(i,groupSize==8?255u:15u);
      }
      if(shared&&!batchReady.test(i)&&(member==1||member==5)){
        int available=groupSize-member;
        if(available>=4&&renderBatch<4>(i,*shared,rendered.data()+i))batchReady.set(i,15u);
        else if(available==3&&renderBatch<3>(i,*shared,rendered.data()+i))batchReady.set(i,7u);
      }
      float weighted=batchReady.test(i)?rendered[i]:renderVoice(v,shared);rendered[i]=weighted;
      if(group>=0){weighted/=members;groupOutput[group]+=weighted;if(stereo){groupLeft[group]+=weighted*panLeft[member];groupRight[group]+=weighted*panRight[member];}}
      else {out+=weighted;outLeft+=weighted;outRight+=weighted;}
    }
    if(groupLive)for(int g=0;g<groupEnd;++g)if(groups[g].active){
      auto &group=groups[g];float value=normalizeGroup(g,groupOutput[g]);
      float left=stereo?normalizeGroup(g,groupLeft[g]):value,right=stereo?normalizeGroup(g,groupRight[g]):value;
      if(group.fault){clearGroup(g);continue;}
      if(group.fade){float t=1-float(group.fade)/transitionSamples;value=group.previous*(1-t)+value*t;left=group.previousLeft*(1-t)+left*t;right=group.previousRight*(1-t)+right*t;--group.fade;}
      group.last=value;group.lastLeft=left;group.lastRight=right;out+=value;outLeft+=left;outRight+=right;
      if(group.noteFinished){clearGroup(g);continue;}
      bool live=false;for(int m=0;m<groupSize;++m)live|=pool[g*groupSize+m].active;
      if(!live)group={};
    }
    while(poolEnd&&!pool[poolEnd-1].active)--poolEnd;
    renderTopologyTransition(out,outLeft,outRight,rendered);
    if(smoothSteals)renderRetirements(out,outLeft,outRight);
    preLimiterOutput=out*gain;
    preOutputLeft=stereo?outLeft*gain:preLimiterOutput;preOutputRight=stereo?outRight*gain:preLimiterOutput;
    if(topologyRemaining){float t=1-float(topologyRemaining)/transitionSamples;preLimiterOutput=topologyFrom*(1-t)+preLimiterOutput*t;preOutputLeft=topologyFromLeft*(1-t)+preOutputLeft*t;preOutputRight=topologyFromRight*(1-t)+preOutputRight*t;if(!--topologyRemaining&&topologyPending)changed=true;}
    return finishOutput();
  }

 template<class E>static bool holdReady(const E&e){return e.sharedDirectionControl&&e.groups[0].noteShared&&e.sourceSelection[0].data&&e.sourceSelection[1].data&&e.fullBatchReady(0,e.pool[0]);}
 template<class E>static void inject(E&e,int lane){e.pool[lane].highFilter[0]=std::numeric_limits<float>::quiet_NaN();}
 template<class E>static int fading(const E&e){for(int g=0;g<e.groupLimit;++g)if(e.groups[g].active&&e.groups[g].fade)return g*e.groupSize;return -1;}
 template<class E>static bool shared(const E&e,int i){return e.groups[i/e.groupSize].noteShared;}
 template<class E>static void injectFade(E&e,int i,int fault){if(fault==0)e.pool[i].highFilter[0]=std::numeric_limits<float>::quiet_NaN();else e.pool[i].phase[0]=std::numeric_limits<float>::quiet_NaN();}
 template<class E>static bool pending(const E&e){return e.changed;}
 template<class E>static unsigned faults(const E&e){return e.numericalFaults;}
 template<class E>static unsigned stealCount(const E&e){return e.steals;}
};}
int main(){try{_mm_setcsr(_mm_getcsr()|0x8040);int scenes=0;
 xs::table::Document doc;std::vector<float>pcm(128*8);for(int f=0;f<8;++f)for(int i=0;i<128;++i)pcm[f*128+i]=float(.5*std::sin(2*xs::Pi*i/128)+f*.03*std::sin(6*xs::Pi*i/128));doc.slots[0]=xs::table::prepareUser(std::move(pcm),128,8,"ORIGINAL RELEASE TEST");
 for(int rate:{48000,96000})for(int u:{1,2,4,8})for(int source=0;source<6;++source)for(int routing=0;routing<5;++routing){
  xs::State s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=(u==1?0:u==2?1:u==4?2:3)/3.;s[23]=.18;s[12]=.2;s[22]=scenes%2?1:.66;s[28]=scenes%2;s[24]=.4;s[25]=1;s[27]=scenes%2;s[xs::Width]=.8;s[xs::Detune]=.6;s[xs::Curve1]=(scenes%3)/2.;s[xs::Loop2]=.5;s[xs::Curve2]=0;s[15]=s[16]=s[17]=0;s[xs::XMode]=scenes%2?1:.5;s[xs::XDepth]=scenes%3?0:.6;s[xs::Engine1]=s[xs::Engine2]=source==1?1:0;s[xs::RasterFirst]=s[xs::RasterFirst+1]=source==2;
  for(int o=0;o<2;++o)if(source>=3){s[xs::oscParam(o,0)]=source==5?1:.5;s[xs::oscParam(o,1)]=source==5?0:(o?9:31)/65535.;s[xs::oscParam(o,4)]=source==3?0:1;s[xs::oscParam(o,5)]=1;}
  if(routing==0){s[xs::matrixId(6)]=.3;s[xs::matrixId(6,1)]=21/41.;s[xs::matrixId(6,2)]=.1;s[xs::matrixId(0)]=.1;s[xs::matrixId(0,1)]=1/17.;s[xs::matrixId(0,2)]=.8;}
  if(routing==1){s[xs::matrixId(0)]=.1;s[xs::PositionRouteFirst]=.5;s[xs::matrixId(0,2)]=.8;}
  if(routing==2){s[xs::matrixId(0)]=.1;s[xs::matrixId(0,1)]=6/17.;s[xs::matrixId(0,2)]=.8;}
  if(routing==3)s[5]=.1;
  auto a=std::make_unique<xs::DspValidationProbe>();auto b=std::make_unique<xs::Engine>();a->setAssets(&xs::table::factoryBank(),&doc);b->setAssets(&xs::table::factoryBank(),&doc);a->state=b->state=s;a->reset(rate);b->reset(rate);a->transport(125,true,0,true,true);b->transport(125,true,0,true,true);
  for(int n=0;n<4;++n){a->note(48+4*n,true,.7f,n+1);b->note(48+4*n,true,.7f,n+1);}for(int i=0;i<1024;++i){a->next();b->next();}
  bool exact=true;rendering=true;
  for(int i=0;i<4096;++i){
   auto events=[&](auto&e){if(i==401)e.set(22,.9);if(i==997)for(int n=0;n<4;++n)e.note(48+4*n,false,0,n+1);if(i==1501)for(int n=0;n<4;++n)e.note(60+3*n,true,.8f,10+n);if(i==2003)e.set(24,.8);if(i==2301)e.set(xs::Unison,u==8?1/3.:1);if(i==2507)e.set(xs::Unison,(u==1?0:u==2?1:u==4?2:3)/3.);if(i==2801)e.set(xs::Voices,.8);if(i==3003)for(int n=0;n<12;++n)e.note(48+2*n,true,.6f,100+n);if(i==3501)e.allOff();};events(*a);events(*b);
   if(i<3072&&(i%7==3||i==401)){double value=.001+.998*((i*13)%997)/996.;a->set(12,value);b->set(12,value);}
   a->next();b->next();float al=a->outputLeft(),ar=a->outputRight(),bl=b->outputLeft(),br=b->outputRight();exact&=std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0;
   if(!exact){rendering=false;std::cerr<<"scene="<<scenes<<" frame="<<i<<" rate="<<rate<<" u="<<u<<" source="<<source<<" routing="<<routing<<'\n';throw std::runtime_error("Group consumption changed audio");}
  }
  rendering=false;check(!xs::DspValidationProbe::faults(*a)&&!xs::DspValidationProbe::faults(*b),"numerical fault");check(xs::DspValidationProbe::stealCount(*a)==xs::DspValidationProbe::stealCount(*b),"steal policy changed");++scenes;
 }
 for(int u:{4,8})for(int lane=0;lane<u;++lane)for(int table:{0,1}){
  auto a=std::make_unique<xs::DspValidationProbe>();auto b=std::make_unique<xs::Engine>();
  auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=u==8?1:2/3.;s[xs::Width]=.8;s[23]=.2;if(table){for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=(o?9:31)/65535.;s[xs::oscParam(o,4)]=0;s[xs::oscParam(o,5)]=1;}s[27]=1;s[xs::matrixId(6)]=.3;s[xs::matrixId(6,1)]=21/41.;s[xs::matrixId(6,2)]=.8;}
  a->setAssets(&xs::table::factoryBank());b->setAssets(&xs::table::factoryBank());a->state=b->state=s;a->reset(48000);b->reset(48000);a->note(60,true,.7f,1);b->note(60,true,.7f,1);
  for(int i=0;i<4096;++i){a->next();b->next();}
  if(table)check(xs::DspValidationProbe::holdReady(*a)&&xs::DspValidationProbe::holdReady(*b),"HOLD Direction fault test did not reach the full fast path");
  xs::DspValidationProbe::inject(*a,lane);xs::DspValidationProbe::inject(*b,lane);
  rendering=true;for(int i=0;i<256;++i){a->next();b->next();float al=a->outputLeft(),ar=a->outputRight(),bl=b->outputLeft(),br=b->outputRight();check(std::memcmp(&al,&bl,4)==0&&std::memcmp(&ar,&br,4)==0,"fault-path sum mismatch");}rendering=false;
  check(xs::DspValidationProbe::faults(*a)>0&&xs::DspValidationProbe::faults(*a)==xs::DspValidationProbe::faults(*b),"fault not detected or policy mismatch");
 }

 int shared=0;
 for(int rate:{48000,96000})for(int u:{2,4,8})for(int source:{0,1,2})for(int member=0;member<u;++member)for(int fault:{0,1})for(int delay:{2,16,40}){
  auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=(u==2?1:u==4?2:3)/3.;s[23]=.2;s[12]=1;s[xs::Width]=.8;s[xs::Detune]=.6;
  if(source){for(int o=0;o<2;++o){s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=(o?9:31)/65535.;s[xs::oscParam(o,4)]=source==1?0:1;s[xs::oscParam(o,5)]=1;}s[27]=1;s[xs::matrixId(6)]=.3;s[xs::matrixId(6,1)]=21/41.;s[xs::matrixId(6,2)]=.8;}
  auto a=std::make_unique<xs::DspValidationProbe>();auto b=std::make_unique<xs::Engine>();a->setAssets(&xs::table::factoryBank());b->setAssets(&xs::table::factoryBank());a->state=b->state=s;a->reset(rate);b->reset(rate);
  for(int n=0;n<128/u;++n){a->note(48+n%24,true,.7f,n+1);b->note(48+n%24,true,.7f,n+1);}for(int i=0;i<2048;++i){a->next();b->next();}
  for(int n=0;n<4;++n){a->note(60+n*4,true,.8f,1000+n);b->note(60+n*4,true,.8f,1000+n);}
  for(int i=0;i<delay;++i){a->next();b->next();}
  int first=xs::DspValidationProbe::fading(*a);check(first>=0&&first==xs::DspValidationProbe::fading(*b),"no matching fade");shared+=xs::DspValidationProbe::shared(*b,first);
  xs::DspValidationProbe::injectFade(*a,first+member,fault);xs::DspValidationProbe::injectFade(*b,first+member,fault);
  for(int i=0;i<256;++i){a->next();b->next();float al=a->outputLeft(),ar=a->outputRight(),bl=b->outputLeft(),br=b->outputRight();if(std::memcmp(&al,&bl,4)||std::memcmp(&ar,&br,4)){std::cerr<<"rate="<<rate<<" u="<<u<<" source="<<source<<" member="<<member<<" fault="<<fault<<" delay="<<delay<<" frame="<<i<<" shared="<<xs::DspValidationProbe::shared(*b,first)<<'\n';throw std::runtime_error("fade fault audio mismatch");}}
  check(xs::DspValidationProbe::faults(*a)==xs::DspValidationProbe::faults(*b),"fault policy differs");++scenes;
 }
 check(shared>0,"no shared fade fault exercised");
 check(!allocations,"render/control/event allocation");std::cout<<"PASS "<<scenes<<" ordinary/fading scenes plus 24 stable member-fault scenes (240 ordinary, 504 fading faults across EVERY member); 48/96k, U1/2/4/8, six sources, general/global-Position/global-XMOD/no-route controls, held/releasing notes, simultaneous other edits, topology/stealing and zero allocations\n";
 return 0;
}catch(const std::exception&e){rendering=false;std::cerr<<e.what()<<'\n';return 1;}}
