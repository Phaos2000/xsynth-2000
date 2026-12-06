const fs=require('fs');
const rd=f=>fs.readFileSync(f,'utf8').replace(/\r\n/g,'\n'), wr=(f,s)=>fs.writeFileSync(f,s.replace(/\n/g,'\r\n'));
const rep=(s,a,b)=>{if(!s.includes(a))throw new Error('miss '+a.slice(0,40));return s.replace(a,b);};
let r=rd('TableReader.h');
r=rep(r,"  std::vector<Level> levels;\n};","  std::vector<Level> levels;\n  // Set by markLevels when band harmonics never rise; enables chooseBandNear's exact local search.\n  bool descending=false;\n};\ninline void markLevels(Table&t){t.descending=!t.levels.empty();for(size_t i=0;i+1<t.levels.size();++i)if(t.levels[i].harmonic<t.levels[i+1].harmonic)t.descending=false;}");
r=rep(r,"      if(!f||t.levels.empty()||t.levels.back().harmonic!=0)throw std::runtime_error(\"incomplete prepared bank\");\n","      if(!f||t.levels.empty()||t.levels.back().harmonic!=0)throw std::runtime_error(\"incomplete prepared bank\");\n      markLevels(t);\n");
r=rep(r,"struct Address {int a,b;float fraction;};",
`// Same result as chooseBand bit for bit. With non-rising harmonics the qualifying levels
// form a suffix, so the search starts at the previous choice (hint) instead of level 0;
// blend is exactly 1 without the division once available>=2*harmonic.
P8_INLINE BandChoice chooseBandNear(const Table&t,double frequency,double sr,int hint){
  double available=frequency==0?1e300:.45*sr/std::abs(frequency);
  if(!t.descending||!(available==available)||t.levels.size()<2)return chooseBand(t,frequency,sr);
  const Level*L=t.levels.data();const int last=int(t.levels.size())-1;int k=std::clamp(hint,0,last);
  while(k>0&&L[k-1].harmonic<=available)--k;
  while(k<last&&L[k].harmonic>available)++k;
  if(k==last)return {nullptr,&L[last],0};
  const auto&a=L[k];
  return {&a,&L[k+1],available>=2.0*a.harmonic?1.f:float(std::clamp(available/a.harmonic-1.,0.,1.))};
}
inline int bandIndex(const Table&t,const BandChoice&b){
  auto*d=t.levels.data();auto n=t.levels.size();
  if(!b.low||n==0||uintptr_t(b.low)<uintptr_t(d)||uintptr_t(b.low)>=uintptr_t(d+n))return 0;
  return int(b.low-d)-(b.high?1:0);
}
struct Address {int a,b;float fraction;};`);
wr('TableReader.h',r);
let d=rd('DocumentAssets.cpp');
d=rep(d,"  t.levels.push_back({1,0,std::vector<float>(frames)});\n","  t.levels.push_back({1,0,std::vector<float>(frames)});markLevels(t);\n");
wr('DocumentAssets.cpp',d);
let b=rd('TableBatch.h');
b=rep(b,"else h.band=chooseBand(t,h.cycleHz,sr);","else h.band=chooseBandNear(t,h.cycleHz,sr,bandIndex(t,h.band));");
b=rep(b,"        alignas(16)float values[4]{};for(int i=0;i<N;++i)values[i]=planned(t,frames,plan(t,addressed[i],selection.sample,heads[i]->band));result=_mm_load_ps(values);",
`        // Members on different bands: the same arithmetic as planned(), four lanes at once.
        // Point (length 1) levels and lanes without a high band are selected, never blended.
        Address lo[N],hi[N];bool lowPoint[N],highPoint[N];alignas(16)float weights[4]{},useHigh[4]{};
        for(int i=0;i<N;++i){const auto&band=heads[i]->band;const Level*low=band.low;lowPoint[i]=low->length==1;lo[i]=lowPoint[i]?Address{0,0,0}:address(addressed[i],low->length);
          bool high=band.high&&band.blend!=0;
          if(high){highPoint[i]=band.high->length==1;hi[i]=highPoint[i]?Address{0,0,0}:band.high->length==low->length?lo[i]:address(addressed[i],band.high->length);weights[i]=band.blend;uint32_t m=~0u;std::memcpy(useHigh+i,&m,4);}
          else{highPoint[i]=lowPoint[i];hi[i]=lo[i];}}
        auto w=_mm_load_ps(weights),mask=_mm_load_ps(useHigh);
        auto frame=[&](int f){const float*ld[4],*hd[4];
          for(int i=0;i<N;++i){const auto&band=heads[i]->band;const Level*low=band.low;ld[i]=low->samples.data()+size_t(f)*low->length;
            const Level*high=band.high&&band.blend!=0?band.high:low;hd[i]=high->samples.data()+size_t(f)*high->length;}
          auto l=sample<N>(ld,lo,lowPoint),h=sample<N>(hd,hi,highPoint);return select(mask,_mm_add_ps(l,_mm_mul_ps(w,_mm_sub_ps(h,l))),l);};
        result=frame(frames.a);if(frames.blend!=0&&frames.a!=frames.b)result=_mm_add_ps(result,_mm_mul_ps(_mm_set1_ps(frames.blend),_mm_sub_ps(frame(frames.b),result)));`);
wr('TableBatch.h',b);
console.log('ok');
