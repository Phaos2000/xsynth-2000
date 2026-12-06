#include "WaveConvert.h"
#include <cstdio>
using namespace xs::table;
int fails=0;
static void check(const char*name,bool ok,const std::string&info=""){std::printf("%s %s %s\n",ok?"PASS":"FAIL",name,info.c_str());fails+=!ok;}
static const double TAU=6.283185307179586;
static std::vector<float> bl(int L,int H,double t0=0,double gain=.5){std::vector<float>o(L);for(int i=0;i<L;++i){double v=0;for(int k=1;k<=H;++k)v+=std::sin(TAU*k*(i/double(L)+t0))/k;o[i]=float(v*gain);}return o;}
static double err(const std::vector<float>&a,const std::vector<float>&b){double e=0,r=0;for(size_t i=0;i<a.size();++i){e+=(a[i]-b[i])*(a[i]-b[i]);r+=b[i]*b[i];}return 10*std::log10(e/r+1e-30);}
int main(){
  // DFT of arbitrary length matches naive DFT.
  {std::vector<float>x(600);for(int i=0;i<600;++i)x[i]=float(std::sin(i*.37)+.3*std::cos(i*1.1));auto X=convert::dft(x.data(),600);double worst=0;
   for(int k=0;k<600;k+=37){std::complex<double>s=0;for(int i=0;i<600;++i)s+=double(x[i])*std::polar(1.,-TAU*k*i/600);worst=std::max(worst,std::abs(s-X[k]));}
   check("Bluestein DFT n=600",worst<1e-6,"max diff "+std::to_string(worst));}
  // Band-limited 600-sample saw (H=200) resampled to 2048 equals the analytic one.
  {auto src=bl(600,200),want=bl(2048,200);auto got=convert::resampleCycle(src.data(),600,2048);double e=err(got,want);check("600 -> 2048 band-limited saw",e<-100,std::to_string(e)+" dB");}
  {auto src=bl(3000,400),want=bl(2048,400);auto got=convert::resampleCycle(src.data(),3000,2048);double e=err(got,want);check("3000 -> 2048 (downsample)",e<-100,std::to_string(e)+" dB");}
  {auto src=bl(2048,1000),want=bl(256,127);auto got=convert::resampleCycle(src.data(),2048,256);double e=err(got,want);check("2048 -> 256 drops harmonics >127",e<-100,std::to_string(e)+" dB");}
  // Nyquist cosine handling: n=4 [1,-1,1,-1] -> 8 keeps a cosine at harmonic 2.
  {std::vector<float>x{1,-1,1,-1};auto y=convert::resampleCycle(x.data(),4,8);bool ok=true;for(int i=0;i<8;++i)ok&=std::abs(y[i]-float(std::cos(TAU*2*i/8)))<1e-6;check("source Nyquist cosine",ok);}
  // AKWF 600 single -> 2048, details string.
  {auto x=bl(600,100);auto l=analyzeLayout(x);auto c=convertLayout(x,l);check("AKWF 600 single -> 1x2048",c.length==2048&&c.frames==1&&c.resampled,c.details);}
  // Power-of-two table kept bit-exact.
  {std::vector<float>x;for(int f=0;f<8;++f){auto c=bl(1024,40,f*.01,.4);x.insert(x.end(),c.begin(),c.end());}auto l=analyzeLayout(x);auto c=convertLayout(x,l);check("1024x8 kept exact",c.length==1024&&c.frames==8&&c.samples==x&&!c.resampled&&!c.peakFitted,c.details);}
  // 300 frames reduced to 256 evenly, first/last kept, samples preserved.
  {std::vector<float>x;for(int f=0;f<300;++f){auto c=bl(2048,30,f/300.,.3);x.insert(x.end(),c.begin(),c.end());}auto l=analyzeLayout(x);auto c=convertLayout(x,l);
   bool ends=std::equal(c.samples.begin(),c.samples.begin()+2048,x.begin())&&std::equal(c.samples.end()-2048,c.samples.end(),x.end()-2048);
   check("2048x300 -> 256 frames, ends kept",c.frames==256&&c.reduced&&ends,c.details);}
  // Hot input: peak fitted and reported; quiet input not boosted.
  {auto x=bl(2048,50,0,1.5);auto l=analyzeLayout(x);auto c=convertLayout(x,l);float p=0;for(float v:c.samples)p=std::max(p,std::abs(v));check("clipping source fitted to peak 1",c.peakFitted&&std::abs(p-1)<1e-6,c.details);}
  {auto x=bl(2048,50,0,.01);auto l=analyzeLayout(x);auto c=convertLayout(x,l);check("quiet source not boosted",!c.peakFitted&&c.samples==x,c.details);}
  // Repeats averaged.
  {std::vector<float>x;auto one=bl(512,60);for(int r=0;r<4;++r)x.insert(x.end(),one.begin(),one.end());auto l=analyzeLayout(x);auto c=convertLayout(x,l);check("4 repeats -> one 512 cycle",c.frames==1&&c.length==512&&err(c.samples,one)<-100,c.details);}
  // Recorded layouts are refused (they go to the pitch path).
  {Layout l;l.kind=LayoutKind::Recorded;bool threw=false;try{convertLayout({0.f,1.f},l);}catch(const std::exception&){threw=true;}check("recording refused by grid converter",threw);}
  std::printf("%d failure(s)\n",fails);return fails!=0;
}
