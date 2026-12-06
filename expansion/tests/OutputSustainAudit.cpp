// GPL-2.0-or-later. Four-second musical chords complement the short stress grid.
#define main audio_audit_entry
#include "HostCorrectionsAudio.cpp"
#undef main
int main(int argc,char**argv){try{
 check(argc==2,"review directory required");std::filesystem::path out=argv[1];
 std::ofstream csv(out/"benchmarks/output-sustained-chords.csv");
 csv<<"source,unison,resonant,notes,samples,peak,rms,crest_db,overs,over_percent,overs_after_minus6db,maximum_clip_run,filter_state_peak\n";
 int cases=0;const auto&bank=xs::table::factoryBank();
 for(int source=0;source<7;++source)for(int u=0;u<4;++u)for(int resonant:{0,1}){
  auto s=xs::defaults();s[xs::VoiceMode]=1;s[xs::Voices]=1;s[xs::Unison]=u/3.;s[xs::Detune]=.6;s[23]=.5;
  s[21]=resonant?.25:1.;s[22]=resonant?1.:0.;s[28]=1;s[7]=.5;s[11]=s[17]=1;s[1]=.3;
  s[24]=(source==0?0:source==1?2:5)/5.;s[25]=.8;s[xs::Engine1]=s[xs::Engine2]=source==1;s[xs::RasterFirst]=s[xs::RasterFirst+1]=source==2;
  if(source>=3)for(int o=0;o<2;++o){if(source==6&&o==0){s[xs::RasterFirst]=1;continue;}s[xs::oscParam(o,0)]=.5;s[xs::oscParam(o,1)]=(source==3?4:source==4?5:source==5?32:0)/65535.;s[xs::oscParam(o,3)]=o?.75:.25;s[xs::oscParam(o,4)]=source==3?0:source==4?.5:1.;s[xs::oscParam(o,5)]=1;}
  xs::Engine e;e.setAssets(&bank);configure(e,s);for(int note:{48,52,55,59})e.note(note,true,.7f,note);
  Metric raw;size_t after6=0,run=0,longest=0;float filter=0;
  for(int n=0;n<192000;++n){float y=e.next(),x=xs::DspValidationProbe::pre(e);check(std::isfinite(x),"nonfinite sustained output");check(y==x,"unexpected output transformation");raw.add(x);after6+=std::abs(x)>2;run=std::abs(x)>1?run+1:0;longest=std::max(longest,run);filter=std::max(filter,xs::DspValidationProbe::filterPeak(e));}
  check(!xs::DspValidationProbe::faults(e),"sustained numerical fault");
  csv<<source<<','<<xs::UnisonCounts[u]<<','<<resonant<<",4,"<<raw.count<<','<<raw.peak<<','<<raw.rms()<<','<<20*std::log10(raw.peak/std::max(1e-30,raw.rms()))<<','<<raw.clip<<','<<100.*raw.clip/raw.count<<','<<after6<<','<<longest<<','<<filter<<'\n';++cases;
 }
 std::cout<<"PASS "<<cases<<" four-second C-major-seven chord traces, including resonant extremes; approved finite floating-point output verified\n";
 return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
