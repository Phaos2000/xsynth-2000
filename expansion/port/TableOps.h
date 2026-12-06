// GPL-2.0-or-later. EDIT table commands (design §4.4): duplicate and delete a
// frame, and MORPH FILL between keyframes. Portable; run on the worker.
#pragma once
#include "WaveResynth.h"
#include <algorithm>
#include <set>
#include <stdexcept>
#include <vector>

namespace xs::table::edit {
using convert::Complex;
struct TableData {int length=0,frames=0;std::vector<float>pcm;};

inline void duplicateFrame(TableData&t,int frame){
  if(frame<0||frame>=t.frames)throw std::runtime_error("No such frame");
  if(t.frames>=analyze::MaxFrames)throw std::runtime_error("A table holds at most 256 frames");
  auto at=t.pcm.begin()+ptrdiff_t(size_t(frame)*size_t(t.length));std::vector<float>copy(at,at+t.length);
  t.pcm.insert(at+t.length,copy.begin(),copy.end());++t.frames;
}
inline void deleteFrame(TableData&t,int frame){
  if(frame<0||frame>=t.frames)throw std::runtime_error("No such frame");
  if(t.frames<=1)throw std::runtime_error("A table needs at least one frame");
  auto at=t.pcm.begin()+ptrdiff_t(size_t(frame)*size_t(t.length));t.pcm.erase(at,at+t.length);--t.frames;
}
// Keyframe indices after an insert or delete at `frame`.
inline std::set<int> shiftKeys(const std::set<int>&keys,int frame,bool inserted){
  std::set<int>out;for(int k:keys){if(inserted)out.insert(k>frame?k+1:k);else if(k!=frame)out.insert(k>frame?k-1:k);}return out;
}
inline bool powerOfTwo(int n){return n>=16&&(n&(n-1))==0;}

// MORPH FILL: every frame strictly between two neighbouring keyframes becomes
// the waveform morph of those two (power-domain magnitude, shortest-path phase
// per harmonic, design §14 item 2). Keyframes themselves never change, so the
// fill meets them exactly. Returns the number of frames written.
inline int morphFill(TableData&t,const std::set<int>&keys){
  if(keys.size()<2)throw std::runtime_error("Mark at least two keyframes");
  if(!powerOfTwo(t.length))throw std::runtime_error("Morph fill needs a frame length that is a power of two");
  const int M=t.length;int written=0;
  auto spectrum=[&](int f){std::vector<Complex>X(t.pcm.begin()+ptrdiff_t(size_t(f)*M),t.pcm.begin()+ptrdiff_t(size_t(f+1)*M));convert::fft(X,false);return X;};
  for(auto it=keys.begin();std::next(it)!=keys.end();++it){int a=*it,b=*std::next(it);if(a<0||b>=t.frames)throw std::runtime_error("No such frame");
    if(b-a<2)continue;auto A=spectrum(a),B=spectrum(b);
    for(int f=a+1;f<b;++f){auto X=resynth::morphSpectrum(A,B,double(f-a)/(b-a));
      X[size_t(M/2)]=X[size_t(M/2)].real();X[0]=X[0].real();for(int k=1;k<M/2;++k)X[size_t(M-k)]=std::conj(X[size_t(k)]);
      convert::fft(X,true);for(int i=0;i<M;++i)t.pcm[size_t(f)*M+size_t(i)]=float(X[size_t(i)].real());++written;}}
  // A morph can only reach the louder end's peak; keep the table inside full scale anyway.
  float peak=0;for(float v:t.pcm)peak=std::max(peak,std::abs(v));if(peak>1)for(auto&v:t.pcm)v/=peak;
  return written;
}
} // namespace xs::table::edit
