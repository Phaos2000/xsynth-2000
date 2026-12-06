// GPL-2.0-or-later. ADAPTIVE FRAMES (design §11.3, §12.2): keep frames where the
// timbre changes, drop them where it holds still. Off the audio path.
#pragma once
#include "WaveConvert.h"
#include <algorithm>
#include <cmath>
#include <vector>
namespace xs { namespace table {
// The dense table (evenly spaced frames) is reduced to at most maxFrames so
// that MORPH playback, which blends neighbouring frames linearly by Position,
// rebuilds every dropped frame to within toleranceDb of the table's mean
// power. Each kept frame keeps its original Position (positions[f]); the
// reader maps Position through them, so timing is unchanged. Returns the kept
// dense indices. Nothing changes when every frame is needed or there are < 3.
inline std::vector<int> adaptFrames(Converted&c,int maxFrames,double toleranceDb=-40){
  const int D=c.frames,M=c.length;std::vector<int>keep;
  if(D<3||M<1||c.samples.size()!=size_t(D)*size_t(M)){for(int f=0;f<D;++f)keep.push_back(f);return keep;}
  maxFrames=std::clamp(maxFrames,2,D);
  double power=0;for(float v:c.samples)power+=double(v)*v;power/=double(c.samples.size());
  const double limit=std::max(power,1e-12)*std::pow(10.,toleranceDb/10);
  auto frame=[&](int f){return c.samples.data()+size_t(f)*size_t(M);};
  // Mean squared error of rebuilding dense frame f from kept frames a < f < b.
  auto error=[&](int a,int b,int f){const float*x=frame(f),*p=frame(a),*q=frame(b);double u=double(f-a)/(b-a),e=0;
    for(int i=0;i<M;++i){double d=x[i]-(p[i]+u*(q[i]-p[i]));e+=d*d;}return e/M;};
  std::vector<char>kept(static_cast<size_t>(D),0);kept[0]=kept[size_t(D-1)]=1;int count=2;
  // Greedy: add the worst-rebuilt frame until all fit or the budget is spent.
  // Segment worsts are cached and only the two halves of a split are redone.
  struct Worst{int at=-1;double e=0;};std::vector<Worst>worst(static_cast<size_t>(D)); // indexed by the segment's left key
  auto scan=[&](int a){int b=a+1;while(!kept[size_t(b)])++b;Worst w;for(int f=a+1;f<b;++f){double e=error(a,b,f);if(e>w.e){w.e=e;w.at=f;}}worst[size_t(a)]=w;};
  scan(0);
  while(count<maxFrames){int best=-1;double e=limit;for(int a=0;a<D-1;++a)if(kept[size_t(a)]&&worst[size_t(a)].at>=0&&worst[size_t(a)].e>e){e=worst[size_t(a)].e;best=a;}
    if(best<0)break;int f=worst[size_t(best)].at;kept[size_t(f)]=1;++count;scan(best);scan(f);}
  for(int f=0;f<D;++f)if(kept[size_t(f)])keep.push_back(f);
  if(int(keep.size())==D)return keep;
  std::vector<float>out;out.reserve(keep.size()*size_t(M));c.positions.clear();
  for(int f:keep){out.insert(out.end(),frame(f),frame(f)+M);c.positions.push_back(float(f)/float(D-1));}
  c.positions.back()=1;c.samples=std::move(out);
  const std::string dense=std::to_string(D);if(c.details.rfind(dense+" frames",0)==0)c.details.replace(0,dense.size(),std::to_string(keep.size()));
  c.details+="; ADAPTIVE: kept where the sound changes, from "+dense+" analyzed frames";
  c.frames=int(keep.size());return keep;
}
}} // namespace xs::table
