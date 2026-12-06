const fs=require('fs');const f='threads-src/port/ExpandedEngine.h';let s=fs.readFileSync(f,'utf8');
function rep(a,b,all){const n=s.split(a).length-1;if(n<1||(!all&&n!==1))throw new Error('count '+n+' for '+a.slice(0,60));s=all?s.split(a).join(b):s.replace(a,()=>b);}
rep('#include <emmintrin.h>\n','#include <emmintrin.h>\n#include "GroupWorkers.h"\n');
rep('  mutable unsigned numericalFaults=0;\n',`  mutable unsigned numericalFaults=0;
  unsigned&faultCounter()const{
#ifdef XSYNTH_WORKER_THREADS
    if(workerFaultSink)return *workerFaultSink;
#endif
    return numericalFaults;}
#ifdef XSYNTH_WORKER_THREADS
  GroupWorkers*workers=nullptr;
  unsigned parallelSamples=0,serialSamples=0;
  struct ParallelFrame {const Engine*engine;int end;bool stereo;int groupCount;int shares;std::array<int,MemberCapacity> group;float*output;float*left;float*right;float*rendered;};
  static void renderShare(void*context,int share){auto&f=*static_cast<ParallelFrame*>(context);if(share>=f.shares)return;
    for(int k=share;k<f.groupCount;k+=f.shares)f.engine->renderGroupMembers(f.group[k],f.end,f.stereo,f.output,f.left,f.right,f.rendered);}
  // The member loop of next() for one note group, unchanged except that it
  // keeps its own batch mask. Only reached when every active member sits in
  // the group its pool index implies, so writes stay inside this group.
  void renderGroupMembers(int g,int end,bool stereo,float*groupOutput,float*groupLeft,float*groupRight,float*rendered)const{
    BatchMask batchReady;const int last=std::min(end,(g+1)*groupSize);
    for(int i=g*groupSize;i<last;++i){
      auto &v=pool[i];if(!v.active)continue;
      int group=v.group,member=v.member,members=v.members;Voice*shared=member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;
      if(member==0&&groups[group].noteShared&&groupSize>=4&&!sharedWaveControls&&fullBatchReady(i,v)){
        advanceSharedNote(v);
        renderBatch<4,true>(i,v,rendered+i);
        if(groupSize==8)renderBatch<4,true>(i+4,v,rendered+i+4);
        for(int lane=0;lane<groupSize;++lane){
          const auto&m=pool[i+lane];if(lane&&!m.active)continue;
          const int count=lane?m.members:members,pan=lane?m.member:member;
          float weighted=rendered[i+lane];weighted/=count;
          groupOutput[group]+=weighted;
          if(stereo){groupLeft[group]+=weighted*panLeft[pan];groupRight[group]+=weighted*panRight[pan];}
        }
        i+=groupSize-1;continue;
      }
      if(shared&&!batchReady.test(i)&&(member==1||member==5)){
        int available=groupSize-member;
        if(available>=4&&renderBatch<4>(i,*shared,rendered+i))batchReady.set(i,15u);
        else if(available==3&&renderBatch<3>(i,*shared,rendered+i))batchReady.set(i,7u);
      }
      float weighted=batchReady.test(i)?rendered[i]:renderVoice(v,shared);rendered[i]=weighted;
      weighted/=members;groupOutput[group]+=weighted;if(stereo){groupLeft[group]+=weighted*panLeft[member];groupRight[group]+=weighted*panRight[member];}
    }
  }
  // Parallel only when every active member is in its index-implied group and
  // at least two groups are live; otherwise the existing serial loop runs.
  bool renderParallel(int end,bool stereo,float*groupOutput,float*groupLeft,float*groupRight,float*rendered){
    if(!workers||groupSize<4)return false;
    ParallelFrame f{this,end,stereo,0,0,{},groupOutput,groupLeft,groupRight,rendered};int lastGroup=-1;
    for(int i=0;i<end;++i)if(const auto&v=pool[i];v.active){
      if(v.group<0||v.group!=i/groupSize)return false;
      if(v.group!=lastGroup){f.group[f.groupCount++]=lastGroup=v.group;}
    }
    if(f.groupCount<2)return false;
    f.shares=std::min(f.groupCount,workers->shares());
    workers->run(&Engine::renderShare,&f);
    if(unsigned faults=workers->takeFaults())numericalFaults+=faults;
    return true;
  }
public:
  void attachWorkers(GroupWorkers*w){workers=w;}
  unsigned parallelSampleCount()const{return parallelSamples;}
  unsigned serialSampleCount()const{return serialSamples;}
private:
#endif
`);
rep('{ ++numericalFaults;if(v.group>=0)groups[v.group].fault=true;v={};return 0; }','{ ++faultCounter();if(v.group>=0)groups[v.group].fault=true;v={};return 0; }',true);
rep(`    BatchMask batchReady;
    for(int i=0;i<end;++i) {
      auto &v=pool[i];if(!v.active)continue;
      int group=v.group,member=v.member,members=v.members;Voice*shared=group>=0&&member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;
      if(group>=0&&member==0&&groups[group].noteShared&&groupSize>=4&&!sharedWaveControls&&fullBatchReady(i,v)){`,`    BatchMask batchReady;
#ifdef XSYNTH_WORKER_THREADS
    const bool parallel=renderParallel(end,stereo,groupOutput.data(),groupLeft.data(),groupRight.data(),rendered.data());
    ++(parallel?parallelSamples:serialSamples);
    if(!parallel)
#endif
    for(int i=0;i<end;++i) {
      auto &v=pool[i];if(!v.active)continue;
      int group=v.group,member=v.member,members=v.members;Voice*shared=group>=0&&member>0&&groups[group].noteShared?&pool[group*groupSize]:nullptr;
      if(group>=0&&member==0&&groups[group].noteShared&&groupSize>=4&&!sharedWaveControls&&fullBatchReady(i,v)){`);
fs.writeFileSync(f,s);console.log('ok');
