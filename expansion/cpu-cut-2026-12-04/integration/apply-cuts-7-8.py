# Applies CPU cuts 7 (band-choice validity-range memo) and 8 (vector filter
# state) to an expansion/port folder. Usage: python3 apply-cuts-7-8.py <port dir>
import sys,os
P=sys.argv[1]
def edit(f,pairs):
  p=os.path.join(P,f);raw=open(p,newline='').read();crlf='\r\n' in raw;s=raw.replace('\r\n','\n')
  for o,n in pairs:
    if s.count(o)!=1:sys.exit(f'{f}: anchor not found once: {o[:70]!r}')
    s=s.replace(o,n)
  open(p,'w',newline='').write(s.replace('\n','\r\n') if crlf else s)
edit('TableReader.h',[
("struct BandChoice {const Level*high=nullptr;const Level*low=nullptr;float blend=0;};",
"""// floor/ceiling: the range of `available` for which a full scan returns the
// same level pair (floor<=available<ceiling). Pure memo; never changes a value.
struct BandChoice {const Level*high=nullptr;const Level*low=nullptr;float blend=0;const Table*table=nullptr;double floor=1,ceiling=0;};"""),
("""  for(size_t i=0;i+1<t.levels.size();++i){const auto&a=t.levels[i];if(a.harmonic>available)continue;
    return {&a,&t.levels[i+1],float(std::clamp(available/a.harmonic-1.,0.,1.))};}
  return {nullptr,&t.levels.back(),0};
}""","""  // prefix = smallest harmonic skipped so far; the scan picks the same level
  // for every available in [harmonic, prefix).
  double prefix=std::numeric_limits<double>::infinity();
  for(size_t i=0;i+1<t.levels.size();++i){const auto&a=t.levels[i];if(a.harmonic>available){prefix=std::min(prefix,double(a.harmonic));continue;}
    return {&a,&t.levels[i+1],float(std::clamp(available/a.harmonic-1.,0.,1.)),&t,double(a.harmonic),prefix};}
  return {nullptr,&t.levels.back(),0,&t,-std::numeric_limits<double>::infinity(),prefix};
}
// Same result as chooseBand, reusing the previous level pair while the
// frequency stays inside its validity range (pitch modulation, vibrato).
P8_INLINE BandChoice chooseBandNear(const Table&t,double frequency,double sr,const BandChoice&previous){
  double available=frequency==0?1e300:.45*sr/std::abs(frequency);
  if(previous.table==&t&&available>=previous.floor&&available<previous.ceiling){
    BandChoice b=previous;if(b.high)b.blend=float(std::clamp(available/b.high->harmonic-1.,0.,1.));return b;}
  return chooseBand(t,frequency,sr);
}"""),
("#include <algorithm>\n","#include <algorithm>\n#include <limits>\n"),
("band=chooseBand(*config.table,frequency,sr,s);lastFrequency","band=s?chooseBand(*config.table,frequency,sr,s):chooseBandNear(*config.table,frequency,sr,band);lastFrequency"),
("void assign(Config c,double p){config=c;phase=p;","void assign(Config c,double p){config=c;phase=p;band.table=nullptr;"),
])
edit('TableBatch.h',[("else h.band=chooseBand(t,h.cycleHz,sr);","else h.band=chooseBandNear(t,h.cycleHz,sr,h.band);")])
edit('TableOscillator.h',[("band=chooseBand(t,frequency,sr);lastHz","band=chooseBandNear(t,frequency,sr,band);lastHz"),
("void assign(Selection c){selection=c;","void assign(Selection c){selection=c;band.table=nullptr;")])
edit('ExpandedEngine.h',[
("""    for(int i=0;i<N;++i)v[i]->highFilter[field]=lanes[i];
  }""","""    for(int i=0;i<N;++i)v[i]->highFilter[field]=lanes[i];
  }
  // All four filter-state fields of N members as field vectors: one 16-byte
  // load and store per member plus a 4x4 transpose (pure data movement, same
  // bits as the per-field gather/store). Untouched fields store back unchanged.
  template<int N,class V> struct FilterLanes {
    __m128 f[4];V**v;
    explicit FilterLanes(V**members):v(members){
      f[0]=_mm_loadu_ps(v[0]->highFilter);f[1]=_mm_loadu_ps(v[1]->highFilter);f[2]=_mm_loadu_ps(v[2]->highFilter);
      f[3]=N==4?_mm_loadu_ps(v[N-1]->highFilter):_mm_setzero_ps();_MM_TRANSPOSE4_PS(f[0],f[1],f[2],f[3]);}
    void store(){__m128 a=f[0],b=f[1],c=f[2],d=f[3];_MM_TRANSPOSE4_PS(a,b,c,d);
      _mm_storeu_ps(v[0]->highFilter,a);_mm_storeu_ps(v[1]->highFilter,b);_mm_storeu_ps(v[2]->highFilter,c);if constexpr(N==4)_mm_storeu_ps(v[3]->highFilter,d);}
  };"""),
("""      for(int i=0;i<stages;++i){auto oldBand=gatherFilter<N>(v,i*2),oldLow=gatherFilter<N>(v,i*2+1);""",
"""      FilterLanes<N,V> state(v);
      for(int i=0;i<stages;++i){auto oldBand=state.f[i*2],oldLow=state.f[i*2+1];"""),
("""        storeFilter<N>(v,i*2,_mm_sub_ps(_mm_mul_ps(two,band),oldBand));storeFilter<N>(v,i*2+1,_mm_sub_ps(_mm_mul_ps(two,low),oldLow));""",
"""        state.f[i*2]=_mm_sub_ps(_mm_mul_ps(two,band),oldBand);state.f[i*2+1]=_mm_sub_ps(_mm_mul_ps(two,low),oldLow);"""),
("""      alignas(16)float result[4];_mm_store_ps(result,highInput);for(int i=0;i<N;++i)output[i]=result[i];return;""",
"""      state.store();
      alignas(16)float result[4];_mm_store_ps(result,highInput);for(int i=0;i<N;++i)output[i]=result[i];return;"""),
("""    double alpha=note.resonanceStrength>0?highcut::radialAlpha(note.highG,note.resonanceStrength):0;
""","""    double alpha=note.resonanceStrength>0?highcut::radialAlpha(note.highG,note.resonanceStrength):0;
    FilterLanes<N,V> state(v);
"""),
("""      auto oldBand=gatherFilter<N>(v,i*2),oldLow=gatherFilter<N>(v,i*2+1);
""","""      auto oldBand=state.f[i*2],oldLow=state.f[i*2+1];
"""),
("""      storeFilter<N>(v,i*2,nextBand);storeFilter<N>(v,i*2+1,nextLow);""","""      state.f[i*2]=nextBand;state.f[i*2+1]=nextLow;"""),
("""    auto result=highInput;
""","""    state.store();
    auto result=highInput;
"""),
])
print('cuts 7+8 applied')
