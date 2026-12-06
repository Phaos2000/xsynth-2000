# Re-apply the CPU-cut state of the wip branch (faabe98) to the integration port:
# revert cuts 1+2 (band hint search, four-lane mixed-band reads), add cut 6
# (extra-LFO kind memo), cut 7 (band-choice validity memo, current BAND law) and
# cut 8 (FilterLanes). Line endings are preserved. Usage: python3 apply-cuts-on-port.py <port dir>
import sys,re
P=sys.argv[1]
def edit(f,pairs):
    p=P+'/'+f;raw=open(p,newline='').read();crlf='\r\n' in raw;s=raw.replace('\r\n','\n')
    for x in pairs:
        if callable(x):s=x(s);continue
        a,b=x
        assert s.count(a)==1,(f,a[:80],s.count(a));s=s.replace(a,b)
    open(p,'w',newline='').write(s.replace('\n','\r\n') if crlf else s)
def cut(s,start,end_marker):
    a=s.index(start);b=s.index(end_marker,a)+len(end_marker);return s[:a]+s[b:]
edit('TableReader.h',[
 ('#include <algorithm>\n','#include <limits>\n#include <algorithm>\n'),
 ("  // Set by markLevels when band harmonics never rise; enables chooseBandNear's exact local search.\n  bool descending=false;\n",''),
 (lambda s:cut(s,'inline void markLevels(Table&t){','\n')),
 ('      markLevels(t);\n',''),
 ('struct BandChoice {const Level*high=nullptr;const Level*low=nullptr;float blend=0;};',
  '// floor/ceiling: the range of `available` for which a full scan returns the\n// same level pair (floor<=available<ceiling). Pure memo; never changes a value.\nstruct BandChoice {const Level*high=nullptr;const Level*low=nullptr;float blend=0;const Table*table=nullptr;double floor=1,ceiling=0;};'),
 ('  for(size_t i=0;i+1<t.levels.size();++i){const auto&a=t.levels[i];if(a.harmonic>available)continue;\n    return {&a,&t.levels[i+1],float(std::clamp((available/a.harmonic-1.)/.19,0.,1.))};}\n  return {nullptr,&t.levels.back(),0};\n}',
  '  // prefix = smallest harmonic skipped so far; the scan picks the same level\n  // for every available in [harmonic, prefix).\n  double prefix=std::numeric_limits<double>::infinity();\n  for(size_t i=0;i+1<t.levels.size();++i){const auto&a=t.levels[i];if(a.harmonic>available){prefix=std::min(prefix,double(a.harmonic));continue;}\n    return {&a,&t.levels[i+1],float(std::clamp((available/a.harmonic-1.)/.19,0.,1.)),&t,double(a.harmonic),prefix};}\n  return {nullptr,&t.levels.back(),0,&t,-std::numeric_limits<double>::infinity(),prefix};\n}'),
 (lambda s:cut(s,'// Same result as chooseBand bit for bit. With non-rising','  return int(b.low-d)-(b.high?1:0);\n}\n')),
 ('struct Address {int a,b;float fraction;};',
  '// Same result as chooseBand, reusing the previous level pair while the\n// frequency stays inside its validity range (pitch modulation, vibrato).\nP8_INLINE BandChoice chooseBandNear(const Table&t,double frequency,double sr,const BandChoice&previous){\n  double available=frequency==0?1e300:.55*sr/std::abs(frequency);\n  if(previous.table==&t&&available>=previous.floor&&available<previous.ceiling){\n    BandChoice b=previous;if(b.high)b.blend=float(std::clamp((available/b.high->harmonic-1.)/.19,0.,1.));return b;}\n  return chooseBand(t,frequency,sr);\n}\nstruct Address {int a,b;float fraction;};'),
 ('  void assign(Config c,double p){config=c;phase=p;lastFrequency','  void assign(Config c,double p){config=c;phase=p;band.table=nullptr;lastFrequency'),
 ('      band=chooseBand(*config.table,frequency,sr,s);lastFrequency=frequency;lastSr=sr;}','      band=s?chooseBand(*config.table,frequency,sr,s):chooseBandNear(*config.table,frequency,sr,band);lastFrequency=frequency;lastSr=sr;}'),
])
edit('DocumentAssets.cpp',[('t.levels.push_back({1,0,std::vector<float>(frames)});markLevels(t);','t.levels.push_back({1,0,std::vector<float>(frames)});')])
def revert2(s):
    a=s.index('        // Members on different bands: the same arithmetic as planned(), four')
    b=s.index('      }\n',a)
    return s[:a]+'        alignas(16)float values[4]{};for(int i=0;i<N;++i)values[i]=planned(t,frames,plan(t,addressed[i],selection.sample,heads[i]->band));result=_mm_load_ps(values);\n'+s[b:]
edit('TableBatch.h',[('else h.band=chooseBandNear(t,h.cycleHz,sr,bandIndex(t,h.band));','else h.band=chooseBandNear(t,h.cycleHz,sr,h.band);'),(revert2)])
edit('TableOscillator.h',[('    void assign(Selection c){selection=c;previousPulseDuty.fill(-1);','    void assign(Selection c){selection=c;band.table=nullptr;previousPulseDuty.fill(-1);'),
 ('        band=chooseBand(t,frequency,sr);lastHz=frequency;lastSr=sr;','        band=chooseBandNear(t,frequency,sr,band);lastHz=frequency;lastSr=sr;')])
# Cut 8 and cut 6 in ExpandedEngine.h: regions taken from the reference engine (faabe98).
if len(sys.argv)>2:
    ref=open(sys.argv[2],newline='').read().replace('\r\n','\n')
    A='  // SIMD lanes represent distinct members.';B='    alignas(16) float lanes[4];_mm_store_ps(lanes,result);for(int i=0;i<N;++i)output[i]=lanes[i];'
    def region(s):a=s.index(A);b=s.index(B,a)+len(B);return a,b
    ra,rb=region(ref);R=ref[ra:rb]
    def cut8(s):a,b=region(s);return s[:a]+R+s[b:]
    k0='  std::array<lfoMotion::Settings,4> lfoSettings{};\n'
    k1=ref[ref.index('  // CPU cut 2026-12-05: memo of discrete() for extra LFO'):ref.index('  std::array<LfoKindCache,4> lfoKindCache{};\n')+len('  std::array<LfoKindCache,4> lfoKindCache{};\n')]
    old6=' int lfoKind=index?discrete(lfoParam(index,3),state[lfoParam(index,3)]):this->lfoKind;\n int randomKind=index?discrete(lfoParam(index,7),state[lfoParam(index,7)]):this->randomKind;\n'
    a=ref.index(' int lfoKind=this->lfoKind,randomKind=this->randomKind;\n');b=ref.index('\n',ref.index(' if(index){auto&kc=lfoKindCache[index];',a))+1
    edit('ExpandedEngine.h',[cut8,(k0,k0+k1),(old6,ref[a:b])])
