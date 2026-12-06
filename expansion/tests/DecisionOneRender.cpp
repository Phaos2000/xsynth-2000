// GPL-2.0-or-later. Offline evidence tool for the CPU cut, never in the plugin.
// Renders the same engine build twice per scene: modulation evaluated every
// sample (shipping default) and every 8 samples (controlRateMatrix). Writes
// level-matched WAV pairs plus a difference file, and measures note onsets.
// Usage: decision_one_render <out dir> <high-cpu.XseDev> <song.XseDev>
#include "Core.h"
#include "CpuCutWorst.h"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <iterator>
#include <string>
#include <vector>
#include <memory>
#include <algorithm>
#include <xmmintrin.h>
#include <complex>
#include <cmath>
#include <chrono>
namespace xs{struct LfoFeatureProbe{static bool&controlRate(Engine&e){return e.controlRateMatrix;}static bool&tailStop(Engine&e){return e.tailStopping;}};}
static bool tailStopSetting=false;
namespace{
struct Hit{int at,pitch,id;bool down;float velocity;};
struct Scene{std::string name,listen;xs::State state;xs::table::Document doc;std::vector<Hit>events;int length;};
struct Audio{std::vector<float>l,r;};
Audio render(const Scene&s,bool everyEight,int shift=0);
// Control: the every-sample render with every note moved 1 sample (0.02 ms) later, re-aligned.
// Shows how far this patch drifts from a change that nobody would call audible.
Audio shifted(const Scene&s){Scene t=s;for(auto&h:t.events)h.at+=1;t.length+=1;Audio c=render(t,false);c.l.erase(c.l.begin());c.r.erase(c.r.begin());return c;}
Audio render(const Scene&s,bool everyEight,int){
 auto engine=std::make_unique<xs::Engine>();auto&e=*engine;xs::table::Document doc=s.doc;
 e.setAssets(&xs::table::factoryBank(),&doc);e.reset(48000);e.transport(125,true,0,true);
 for(int i=0;i<xs::Count;++i)e.set(i,s.state[i]);xs::LfoFeatureProbe::controlRate(e)=everyEight;xs::LfoFeatureProbe::tailStop(e)=tailStopSetting;
 Audio a;a.l.resize(s.length);a.r.resize(s.length);size_t next=0;
 for(int n=0;n<s.length;++n){while(next<s.events.size()&&s.events[next].at==n){auto&h=s.events[next++];e.note(h.pitch,h.down,h.velocity,h.id);}
  e.next();a.l[n]=e.outputLeft();a.r[n]=e.outputRight();}
 return a;
}
void wav(const std::string&path,const Audio&a,float gain){
 std::ofstream f(path,std::ios::binary);auto u32=[&](uint32_t v){f.write((char*)&v,4);};auto u16=[&](uint16_t v){f.write((char*)&v,2);};
 uint32_t bytes=uint32_t(a.l.size()*8);f.write("RIFF",4);u32(36+bytes);f.write("WAVEfmt ",8);u32(16);u16(3);u16(2);u32(48000);u32(48000*8);u16(8);u16(32);f.write("data",4);u32(bytes);
 for(size_t n=0;n<a.l.size();++n){float x[2]={a.l[n]*gain,a.r[n]*gain};f.write((char*)x,8);}
}
double db(double x){return x>1e-30?20*std::log10(x):-600;}
std::vector<uint8_t> load(const char*path){std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void route(xs::State&s,xs::table::Document&doc,int slot,int source,int destination,double amount){
 if(source>10)s[xs::SourceExtensionFirst+slot]=(source-10)/3.;else s[xs::matrixId(slot)]=source/10.;
 if(destination>=xs::LfoModifierDestinationFirst)doc.matrixTargets[slot]=uint8_t(destination);
 else if(slot<6)s[xs::ExpandedDestinationFirst+slot]=(destination+1)/41.;else s[xs::matrixId(slot,1)]=destination/41.;
 s[xs::matrixId(slot,2)]=amount;
}
// Long-term spectrum in third-octave bands (Hann-windowed 8192-point frames, mono sum).
void fft(std::vector<std::complex<double>>&x){size_t n=x.size();for(size_t i=1,j=0;i<n;++i){size_t bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(x[i],x[j]);}
 for(size_t len=2;len<=n;len<<=1){double ang=-2*3.141592653589793/len;std::complex<double>w(std::cos(ang),std::sin(ang));for(size_t i=0;i<n;i+=len){std::complex<double>u(1);for(size_t k=0;k<len/2;++k){auto a=x[i+k],b=x[i+k+len/2]*u;x[i+k]=a+b;x[i+k+len/2]=a-b;u*=w;}}}}
std::vector<double> bands(const Audio&a){const int N=8192;std::vector<double>power(N/2);std::vector<std::complex<double>>x(N);
 for(size_t s=0;s+N<=a.l.size();s+=N/2){for(int n=0;n<N;++n){double w=.5-.5*std::cos(2*3.141592653589793*n/N);x[n]=w*(a.l[s+n]+a.r[s+n])*.5;}fft(x);for(int k=0;k<N/2;++k)power[k]+=std::norm(x[k]);}
 std::vector<double>out;for(int b=0;b<27;++b){double lo=40*std::pow(2.,(b-.5)/3),hi=40*std::pow(2.,(b+.5)/3),e=0;for(int k=0;k<N/2;++k){double f=k*48000./N;if(f>=lo&&f<hi)e+=power[k];}out.push_back(e);}return out;}
// Short-term loudness: RMS in 10 ms windows.
std::vector<double> envelope(const Audio&a){std::vector<double>out;for(size_t s=0;s+480<=a.l.size();s+=480){double e=0;for(size_t n=s;n<s+480;++n)e+=double(a.l[n])*a.l[n]+double(a.r[n])*a.r[n];out.push_back(std::sqrt(e/960));}return out;}
// First sample whose magnitude reaches the threshold, searching from `from`.
int onset(const Audio&a,int from,int to,float threshold){for(int n=from;n<to;++n)if(std::max(std::abs(a.l[n]),std::abs(a.r[n]))>=threshold)return n;return -1;}
}
int main(int argc,char**argv){
 if(argc<4){std::cerr<<"out dir, high-cpu patch, song patch\n";return 1;}
 _mm_setcsr(_mm_getcsr()|0x8040);
 std::string out=argv[1];std::vector<Scene>scenes;
 {Scene s{"1-high-cpu-patch-one-note","Your 'high cpu' patch, one held note (D3) for 2 s then release."};auto b=load(argv[2]);if(!xs::decodeDocument(b.data(),b.size(),s.state,s.doc))return 2;
  s.events={{0,50,0,true,.8f},{96000,50,0,false,0}};s.length=144000;scenes.push_back(s);}
 {Scene s{"2-song-patch-melody","Your 'cpu spike' song patch, the song's eight-note phrase at 125 BPM."};auto b=load(argv[3]);if(!xs::decodeDocument(b.data(),b.size(),s.state,s.doc))return 2;
  int notes[]={50,52,53,57,53,57,52,50};for(int i=0;i<8;++i){if(i)s.events.push_back({i*23040,notes[i-1],i-1,false,0});s.events.push_back({i*23040,notes[i],i,true,1});}s.events.push_back({8*23040,notes[7],7,false,0});s.length=8*23040+48000;scenes.push_back(s);}
 {Scene s{"3-worst-case-64-member-chord","Constructed worst case: 8-note chord, 8 unison members each (64 voices), 12 matrix routes, 4 LFOs, heavy distortion."};s.state=worstState(s.doc,10);
  for(int i=0;i<8;++i){s.events.push_back({i*96,36+i*7,i,true,.9f});s.events.push_back({72000,36+i*7,i,false,0});}s.length=120000;scenes.push_back(s);}
 {Scene s{"4-fast-lfo-max-rate","LFO 1 at its maximum rate, routed through the matrix to oscillator 1 pitch (strong vibrato) and to filter cutoff. Sustained note A3."};s.state=xs::defaults();
  s.state[4]=1;s.state[21]=.35;s.state[22]=.5;route(s.state,s.doc,0,1,0,.5);route(s.state,s.doc,1,1,8,.8);
  s.events={{0,57,0,true,.9f},{96000,57,0,false,0}};s.length=120000;scenes.push_back(s);}
 {Scene s{"5-zero-attack-percussion","Zero-attack percussive hits: amplitude envelope with instant attack, fast pitch-drop and filter snap through the matrix (EG2 to pitch, EG1 to cutoff), velocity to level. Eight hits, each starting at a different position (0..7) inside the 8-sample cycle."};s.state=xs::defaults();
  s.state[9]=0;s.state[10]=.12;s.state[11]=0;s.state[12]=.12;s.state[15]=0;s.state[16]=.06;s.state[17]=0;s.state[18]=.06;s.state[21]=.25;s.state[22]=.4;
  route(s.state,s.doc,0,3,0,.6);route(s.state,s.doc,1,2,8,.9);route(s.state,s.doc,2,4,2,.5);
  for(int i=0;i<8;++i){int at=4800+i*(12000+1);s.events.push_back({at,45,i,true,1});s.events.push_back({at+6000,45,i,false,0});}s.length=4800+8*12001+12000;scenes.push_back(s);}
 if(argc>4&&std::string(argv[4])=="tail"){
  // Tail stopping on/off: every-sample matrix, each scene extended by 5 s so release tails run out.
  std::ofstream t(out+"/tail-stopping.csv");t<<"scene,signal_peak_dbfs,largest_sample_difference,largest_difference_dbfs,difference_below_peak_db,first_differing_sample,seconds_off,seconds_on,time_saved_percent\n";
  for(auto&s:scenes){std::sort(s.events.begin(),s.events.end(),[](auto&a,auto&b){return a.at<b.at||(a.at==b.at&&!a.down&&b.down);});s.length+=240000;
   auto clock=[&](bool on,Audio&a){tailStopSetting=on;auto t0=std::chrono::steady_clock::now();a=render(s,false);return std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();};
   Audio a,b;double sa=clock(false,a),sb=clock(true,b);sa=std::min(sa,clock(false,a));sb=std::min(sb,clock(true,b));
   double peak=0,dpeak=0;long first=-1;for(int n=0;n<s.length;++n){peak=std::max({peak,double(std::abs(a.l[n])),double(std::abs(a.r[n]))});
    double d=std::max(std::abs(double(b.l[n])-a.l[n]),std::abs(double(b.r[n])-a.r[n]));if(d>0&&first<0)first=n;dpeak=std::max(dpeak,d);}
   t<<s.name<<','<<db(peak)<<','<<dpeak<<','<<db(dpeak)<<','<<db(peak)-db(dpeak)<<','<<first<<','<<sa<<','<<sb<<','<<100*(1-sb/sa)<<'\n';
   std::cout<<std::fixed<<std::setprecision(3)<<s.name<<": peak "<<db(peak)<<" dBFS, largest difference "<<dpeak<<" ("<<db(dpeak)<<" dBFS), first differing sample "<<first<<", render "<<sa<<" s -> "<<sb<<" s\n";}
  std::cout<<"DONE\n";return 0;}
 std::ofstream csv(out+"/figures.csv");csv<<"scene,peak_dbfs,rms_dbfs,difference_peak_dbfs,difference_rms_dbfs,difference_below_signal_db,max_abs_sample_difference\n";
 std::ofstream spectral(out+"/spectrum-and-loudness.csv");spectral<<"scene,compared,difference_below_signal_db,largest_third_octave_band_difference_db,at_band_hz,largest_10ms_loudness_difference_db,average_10ms_loudness_difference_db\n";
 std::ofstream onsets(out+"/note-onsets.csv");onsets<<"scene,note,scheduled_sample,position_in_8_cycle,onset_every_sample,onset_every_8,onset_difference_samples,threshold_dbfs,peak_first_5ms_every_sample,peak_first_5ms_every_8\n";
 for(auto&s:scenes){std::sort(s.events.begin(),s.events.end(),[](auto&a,auto&b){return a.at<b.at||(a.at==b.at&&!a.down&&b.down);});
  Audio a=render(s,false),b=render(s,true),d;d.l.resize(s.length);d.r.resize(s.length);
  double peak=0,sum=0,dpeak=0,dsum=0;for(int n=0;n<s.length;++n){d.l[n]=b.l[n]-a.l[n];d.r[n]=b.r[n]-a.r[n];peak=std::max({peak,double(std::abs(a.l[n])),double(std::abs(a.r[n]))});
   sum+=double(a.l[n])*a.l[n]+double(a.r[n])*a.r[n];dpeak=std::max({dpeak,double(std::abs(d.l[n])),double(std::abs(d.r[n]))});dsum+=double(d.l[n])*d.l[n]+double(d.r[n])*d.r[n];}
  double rms=std::sqrt(sum/(2.*s.length)),drms=std::sqrt(dsum/(2.*s.length));
  // One gain for all three files: the every-sample render peaks at -1 dBFS.
  float gain=peak>0?float(std::pow(10.,-1./20)/peak):1;
  wav(out+"/"+s.name+"-A-every-sample.wav",a,gain);wav(out+"/"+s.name+"-B-every-8-samples.wav",b,gain);wav(out+"/"+s.name+"-difference.wav",d,gain);
  csv<<s.name<<','<<db(peak)<<','<<db(rms)<<','<<db(dpeak)<<','<<db(drms)<<','<<db(rms)-db(drms)<<','<<dpeak<<'\n';
  std::cout<<std::fixed<<std::setprecision(2)<<s.name<<": signal rms "<<db(rms)<<" dBFS, difference rms "<<db(drms)<<" dBFS ("<<db(rms)-db(drms)<<" dB below), difference peak "<<db(dpeak)<<" dBFS\n";
  int noteIndex=0;for(auto&h:s.events){if(!h.down)continue;int end=s.length;for(auto&g:s.events)if(g.at>h.at&&g.down){end=std::min(end,g.at);}
   for(float th:{1e-4f,1e-2f}){int oa=onset(a,h.at,end,th),ob=onset(b,h.at,end,th);float pa=0,pb=0;for(int n=h.at;n<std::min(end,h.at+240);++n){pa=std::max({pa,std::abs(a.l[n]),std::abs(a.r[n])});pb=std::max({pb,std::abs(b.l[n]),std::abs(b.r[n])});}
    onsets<<s.name<<','<<noteIndex<<','<<h.at<<','<<h.at%8<<','<<oa<<','<<ob<<','<<(oa>=0&&ob>=0?ob-oa:9999)<<','<<db(th)<<','<<pa<<','<<pb<<'\n';}
   ++noteIndex;}
  {Audio c=shifted(s);const Audio*other[2]={&b,&c};const char*label[2]={"every-8-samples","control: every-sample, notes 1 sample later"};
   for(int k=0;k<2;++k){const Audio&o=*other[k];
   auto ba=bands(a),bb=bands(o);double top=*std::max_element(ba.begin(),ba.end()),worst=0;int worstBand=0;for(int i=0;i<27;++i)if(ba[i]>top*1e-4){double d=std::abs(10*std::log10((bb[i]+1e-30)/(ba[i]+1e-30)));if(d>worst){worst=d;worstBand=i;}}
   auto ea=envelope(a),eb=envelope(o);double ew=0,eavg=0;int counted=0;for(size_t i=0;i<ea.size();++i)if(ea[i]>1e-3*peak){double d=std::abs(db(eb[i])-db(ea[i]));ew=std::max(ew,d);eavg+=d;++counted;}
   double cs=0;for(size_t n=0;n<a.l.size();++n){double x=o.l[n]-a.l[n],y=o.r[n]-a.r[n];cs+=x*x+y*y;}double below=db(rms)-db(std::sqrt(cs/(2.*s.length)));
   spectral<<s.name<<','<<label[k]<<','<<below<<','<<worst<<','<<40*std::pow(2.,worstBand/3.)<<','<<ew<<','<<(counted?eavg/counted:0)<<'\n';
   std::cout<<"  "<<label[k]<<": difference "<<below<<" dB below signal; spectrum: largest band difference "<<worst<<" dB at "<<40*std::pow(2.,worstBand/3.)<<" Hz; loudness over time: largest "<<ew<<" dB, average "<<(counted?eavg/counted:0)<<" dB\n";}}
 }
 std::cout<<"DONE\n";return 0;
}
