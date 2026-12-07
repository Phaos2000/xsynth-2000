// Preset forge: author presets as text, render phrases offline, measure, write WAVs.
#include "Core.h"
#include "ParamText.h"
#include "ParamNames.h"
#include "Morph.h"
#include "ExpandedEngine.h"
#include "DocumentAssets.h"
#include "FactoryData.h"
#include "NewInstanceDefaults.h"
#include "WaveBake.h"
#include "WaveKeyframes.h"
#include "MorphBake.h"
#include "WaveImport.h"
#include <cstdio>
#include <cerrno>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
using namespace xs;
static std::string lower(std::string s){for(auto&c:s)c=char(std::tolower((unsigned char)c));return s;}
static std::string trim(std::string s){size_t a=s.find_first_not_of(" \t\r"),b=s.find_last_not_of(" \t\r");return a==std::string::npos?"":s.substr(a,b-a+1);}
static bool parseDouble(const std::string&text,double&value){
  const std::string input=trim(text); if(input.empty())return false;
  char*end=nullptr; errno=0; value=std::strtod(input.c_str(),&end);
  return end!=input.c_str()&&end==input.c_str()+input.size()&&errno!=ERANGE&&std::isfinite(value);
}
static bool numericId(const std::string&key,int&id){
  if(key.size()<2||key[0]!='#')return false;
  const auto first=key.data()+1,last=key.data()+key.size();
  if(*first<'0'||*first>'9')return false;
  const auto result=std::from_chars(first,last,id);
  return result.ec==std::errc{}&&result.ptr==last&&id>=0&&id<Count;
}
static bool comment(const std::string&line){
  // A leading # is a comment except an explicit numeric assignment. Never
  // silently accept a malformed numeric assignment as a comment.
  if(line.empty()||line[0]!='#')return false;
  if(line.size()==1||std::isspace(static_cast<unsigned char>(line[1])))return true;
  const unsigned char next=static_cast<unsigned char>(line[1]);
  return !std::isdigit(next)&&next!='-'&&next!='+'&&line.find('=')==std::string::npos;
}
static State ctxState;
static std::string hostText(int id,double n){char b[96]{};n=stepped(id,n);auto c=text::context(ctxState);
  if(!text::format(id,n,c,b,sizeof b)){if(id>=ExtraLfoFirst&&id<NewMatrixFirst&&lfoBase(id)==6&&c.hzLaw)text::format(6,n,c,b,sizeof b);else extraText(id,n,b,sizeof b);}return b;}
static std::string name(int id){
  if(matrixSource(id))return "M"+std::to_string(matrixSlot(id)+1)+" Src";
  if(matrixDestination(id))return "M"+std::to_string(matrixSlot(id)+1)+" Dst";
  if(matrixSlot(id)>=0)return "M"+std::to_string(matrixSlot(id)+1)+" Amt";
  switch(id){case 4:return "LFO Rate";case 176:return "EG2 Sync";case 26:return "LFO Wave";case 42:return "LFO Clock";case 57:return "LFO Division";case 43:return "LFO Phase";case 44:return "LFO Polarity";case 45:return "LFO Digital";case Unison:return "Unison";case 51:return "Voice mode";case 52:return "Voices";case 54:return "Bend range";
    case MorphPosition:return "Morph position";case MorphSource:return "Morph source";case MorphDepth:return "Morph depth";case MorphCurve:return "Morph curve";
    case MorphSnapshots:return "Morph snapshots";case MorphSwitch:return "Morph switch";case MorphGlide:return "Morph glide";case MorphImpulse:return "Morph impulse";
    case MorphYPosition:return "Morph Y position";case MorphYSource:return "Morph Y source";}
  char b[64];morph::paramName(id,b,64);return b;}
static std::map<std::string,int> names(){std::map<std::string,int>m;for(int i=0;i<Count;++i){auto n=lower(name(i));if(n.rfind("param ",0)!=0&&!m.count(n))m[n]=i;}m["vco1 shape"]=1;m["vco2 shape"]=3;m["vco1 position"]=150;m["vco2 position"]=156;return m;}
static bool number(const std::string&s0,double&v,std::string&unit){std::string s=s0.rfind("+/-",0)==0?s0.substr(3):s0;char*e=nullptr;errno=0;v=std::strtod(s.c_str(),&e);if(e==s.c_str()||errno==ERANGE||!std::isfinite(v))return false;unit=lower(trim(e));
  if(unit.rfind("khz",0)==0){v*=1000;unit="hz"+unit.substr(3);} if(unit.rfind("s",0)==0&&unit.rfind("st",0)!=0){v*=1000;unit="ms"+unit.substr(1);} return true;}
static double resolve(int id,const std::string&want,bool&ok){
  ok=true;if(lower(want)=="vco1 shape"||lower(want)=="vco2 shape"){auto w=want+" / Position";bool k;double v=resolve(id,w,k);if(k)return v;}if(want.rfind("n:",0)==0){double value=0;ok=parseDouble(want.substr(2),value)&&valid(value);return ok?value:0;}
  if(id==24||id==25||id==26){const char*w[]={"sine","tri","saw up","saw dn","square","pulse"};for(int k=0;k<6;++k)if(lower(want)==w[k])return k/5.;}
  if(id==27||id==28){auto x=lower(want);if(x=="off"||x=="12")return 0;if(x=="on"||x=="24")return 1;}
  int steps=stepsFor(id);
  if(steps>0&&steps<4000){for(int k=0;k<=steps;++k){double n=double(k)/steps;if(lower(hostText(id,n))==lower(want))return n;}}
  double target;std::string unit;if(number(want,target,unit)){double best=1e300,bn=0;
    for(int i=0;i<=8000;++i){double n=i/8000.;double v;std::string u;if(!number(hostText(id,n),v,u))continue;if(u.substr(0,2)!=unit.substr(0,2))continue;
      double d=std::abs(std::log(std::abs(v)+1e-3)-std::log(std::abs(target)+1e-3))+(std::signbit(v)!=std::signbit(target)?10:0)+std::abs(v-target)*1e-6;if(d<best){best=d;bn=n;}}
    if(best<1e299)return bn;}
  ok=false;return 0;}

struct Note{double at,len;int key;float vel;};
struct Preset{std::string name,category,tags,phrase;double bpm=125;State s;morph::Set m;bool hasMorph=false;std::vector<std::pair<double,double>>wheel;std::string notes;};
// Phrases: one bar = 4 beats. Times in beats.
static std::vector<Note> phrase(const std::string&p,int root){std::vector<Note>n;auto add=[&](double a,double l,int k,float v){n.push_back({a,l,k,v});};
  if(p=="bass"){int pat[16]={0,-1,0,12,-1,0,-1,10,0,-1,3,-1,0,12,-1,7};for(int bar=0;bar<4;++bar)for(int i=0;i<16;++i)if(pat[i]>=0)add(bar*4+i*.25,.2,root+pat[i]+(bar==3&&i>11?2:0),i%4==0?1.f:.7f);}
  else if(p=="acid"){int pat[16]={0,0,12,0,3,0,15,0,0,7,0,12,10,0,3,5};for(int bar=0;bar<4;++bar)for(int i=0;i<16;++i)add(bar*4+i*.25,(i%3==1)?.3:.18,root+pat[i],(i%4==2)?1.f:.6f);}
  else if(p=="lead"){int mel[]={12,15,19,17,15,12,10,12, 19,22,24,22,19,17,15,17};double at=0;for(int i=0;i<16;++i){double l=(i%4==3)?1:.5;add(at,l*.95,root+mel[i],i%4==0?1.f:.75f);at+=l;}}
  else if(p=="pad"){int ch[4][4]={{0,3,7,10},{-4,0,3,7},{-2,2,5,9},{0,3,7,14}};for(int c=0;c<4;++c)for(int k:ch[c])add(c*4,3.9,root+12+k,.7f);}
  else if(p=="drone"){add(0,15.5,root,.8f);add(0,15.5,root+7,.6f);}
  else if(p=="stab"){int ch[]={0,3,7,10};double hits[]={0,.75,1.5,2.5,3.25,4,4.75,5.5,6.5,7.25};for(int b=0;b<2;++b)for(double h:hits)for(int k:ch)add(b*8+h,.2,root+12+k,.85f);}
  else if(p=="seq"){int pat[16]={0,12,7,3,0,10,7,15,0,12,7,3,19,10,7,5};for(int bar=0;bar<4;++bar)for(int i=0;i<16;++i)add(bar*4+i*.25,.15,root+12+pat[i],(i%4==0)?.95f:.65f);}
  else if(p=="pluck"){int mel[]={0,7,12,15,14,12,7,3};for(int bar=0;bar<4;++bar)for(int i=0;i<8;++i)add(bar*4+i*.5,.3,root+12+mel[(i+bar*3)%8],(i%2)?.6f:.95f);}
  else if(p=="bell"){int mel[]={24,19,22,17,24,26,19,15};for(int i=0;i<8;++i)add(i*2,1.5,root+mel[i],.8f);}
  else if(p=="fx"){add(0,7.5,root+12,.9f);add(8,7.5,root+19,.9f);}
  else if(p=="perc"){double hits[]={0,1,1.75,2.5,3,4,5,5.75,6.5,7};for(int b=0;b<2;++b)for(int i=0;i<10;++i)add(b*8+hits[i],.12,root+(i%3)*5,i%2?.7f:1.f);}
  else add(0,4,root,.8f);
  return n;}

static table::Document gUsers;
struct Render{std::vector<float>l,r;};
static Render render(const Preset&p,int root,double rate,double beats,bool wheelRamp,float velScale=1,const std::vector<Note>*custom=nullptr){
  auto e=std::make_unique<Engine>();table::Document&users=gUsers;e->state=p.s;e->setAssets(&table::factoryBank(),&users,0);e->reset(rate);
  for(int i=0;i<Count;++i)if(i!=29&&i!=30&&i!=31&&i!=AllNotesOff&&i!=AllSoundsOff&&i!=Pressure&&i!=Sustain&&i!=Sostenuto)e->set(i,p.s[i]);
  e->set(30,.5);e->set(31,0);e->transport(p.bpm,true,0,true,true);
  morph::Runtime rt;rt.setSampleRate(rate);rt.setTempo(p.bpm);if(p.hasMorph)rt.install(p.m,p.s.data(),*e);
  auto notes=custom?*custom:phrase(p.phrase,root);const double spb=60.0/p.bpm*rate;const size_t total=size_t((beats+4*(60.0/p.bpm>0?1:1))*spb);
  struct Ev{size_t t;int key;bool on;float v;};std::vector<Ev>ev;for(auto&n:notes){if(n.at>=beats)continue;ev.push_back({size_t(n.at*spb),n.key,true,std::min(1.f,n.vel*velScale)});ev.push_back({size_t((n.at+n.len)*spb),n.key,false,0});}
  std::stable_sort(ev.begin(),ev.end(),[](const Ev&a,const Ev&b){return a.t<b.t||(a.t==b.t&&!a.on&&b.on);});
  Render out;out.l.resize(total);out.r.resize(total);size_t k=0;
  for(size_t i=0;i<total;++i){
    const bool controlTick = i % morph::TickSamples == 0;
    if(controlTick){
      double wheel = 0;
      if(wheelRamp)wheel=std::clamp((i/(beats*spb)-.4)/.5,0.,1.);
      else if(!p.wheel.empty())wheel=p.wheel[0].second;
      e->set(31,wheel);
    }
    while(k<ev.size()&&ev[k].t<=i){
      const auto& event=ev[k++];
      if(event.on){
        // The note latches this sample's controllers before the voice starts.
        if(rt.isActive())rt.noteOn(event.v,event.key,(i*2654435761u%1000)/1000.,*e);
        e->note(event.key,true,event.v);
      }else e->note(event.key,false);
    }
    if(controlTick&&rt.isActive())rt.tick(*e,rt.inputs(*e));
    e->next();out.l[i]=e->outputLeft();out.r[i]=e->outputRight();}
  return out;}
struct Stats{double peak=0,rms=0,dc=0,centroid=0,hf=0;bool nan=false;};
static Stats stats(const Render&r,double rate){Stats s;double sum=0,dc=0;size_t n=r.l.size();double zc=0,hp=0,prev=0,hpE=0;
  for(size_t i=0;i<n;++i){double m=.5*(r.l[i]+r.r[i]);if(!std::isfinite(m)){s.nan=true;continue;}s.peak=std::max(s.peak,std::max(std::abs((double)r.l[i]),std::abs((double)r.r[i])));sum+=m*m;dc+=m;
    double d=m-prev;hpE+=d*d;prev=m;}
  s.rms=std::sqrt(sum/std::max<size_t>(1,n));s.dc=std::abs(dc/std::max<size_t>(1,n));
  // crude brightness: derivative energy ratio -> equivalent frequency
  s.centroid=std::sqrt(hpE/std::max(sum,1e-20))*rate/(2*3.14159265);return s;}
static void wav(const std::string&f,const Render&r,double rate,double gain){std::ofstream o(f,std::ios::binary);auto w32=[&](uint32_t v){o.write((char*)&v,4);};auto w16=[&](uint16_t v){o.write((char*)&v,2);};
  uint32_t n=uint32_t(r.l.size());o.write("RIFF",4);w32(36+n*4);o.write("WAVEfmt ",8);w32(16);w16(1);w16(2);w32(uint32_t(rate));w32(uint32_t(rate*4));w16(4);w16(16);o.write("data",4);w32(n*4);
  for(uint32_t i=0;i<n;++i)for(float v:{r.l[i],r.r[i]}){double x=std::clamp(v*gain,-1.,1.);w16(uint16_t(int16_t(std::lround(x*32767))));}}
static double db(double x){return 20*std::log10(std::max(x,1e-9));}
// Preserve the true level difference within each pair; only PCM export scales it.
static double auditionGain(const Stats&before,const Stats&after){
  const double rms=std::max(before.rms,after.rms),peak=std::max(before.peak,after.peak);
  return peak>0?std::min(std::pow(10,-18/20.)/std::max(rms,1e-9),
                         std::pow(10,-1/20.)/peak):1;
}
static std::string timestamp(size_t frame,double rate){
  const auto ms=std::llround(1000.*frame/rate);char b[48];
  std::snprintf(b,sizeof b,"%02lld:%02lld.%03lld",ms/60000,(ms/1000)%60,ms%1000);
  return b;
}
static void appendAudition(Render&out,const Render&clip,double gain){
  for(float x:clip.l)out.l.push_back(float(x*gain));
  for(float x:clip.r)out.r.push_back(float(x*gain));
}


static bool parseSpec(const std::string&file,std::vector<Preset>&ps){
  std::ifstream in(file);
  if(!in){std::cerr<<"cannot read recipe file: "<<file<<"\n";return false;}
  auto nm=names();std::string line;int ln=0;bool bad=false;
  std::vector<Preset> parsed; // append only after a wholly valid file
  auto error=[&](const std::string&why){std::cerr<<file<<":"<<ln<<": "<<why<<"\n";bad=true;};
  while(std::getline(in,line)){
    ++ln;line=trim(line);if(line.empty()||comment(line))continue;
    if(line[0]=='@'){
      Preset p;std::stringstream ss(line.substr(1));std::string f[6];
      for(int i=0;i<6&&std::getline(ss,f[i],'|');++i)f[i]=trim(f[i]);
      std::string extra;
      if(std::getline(ss,extra,'|')){error("too many preset header fields");continue;}
      if(f[0].empty()){error("preset name is missing");continue;}
      p.name=f[0];p.category=f[1];p.tags=f[2];p.phrase=f[3];p.notes=f[5];
      if(!f[4].empty()&&(!parseDouble(f[4],p.bpm)||p.bpm<=0)){error("invalid positive BPM");continue;}
      p.s=newInstanceState();ctxState=p.s;parsed.push_back(p);continue;
    }
    if(parsed.empty()){error("parameter before preset header");continue;}
    auto&p=parsed.back();int point=0;std::string l=line;
    if(l.size()>2&&l[1]==':'&&std::string("BCD").find(l[0])!=std::string::npos){point=l[0]-'A';l=l.substr(2);}
    auto eq=l.find('=');if(eq==std::string::npos){error("no =");continue;}
    std::string key=lower(trim(l.substr(0,eq))),val=trim(l.substr(eq+1));
    if(key.empty()||val.empty()){error("missing parameter name or value");continue;}
    if(key=="wheel"){
      double value=0;
      if(!parseDouble(val,value)||!valid(value)){error("wheel must be finite and in [0,1]");continue;}
      p.wheel={{0,value}};continue;
    }
    int id=-1;
    if(key[0]=='#'){if(!numericId(key,id)){error("invalid or out-of-range parameter id: "+key);continue;}}
    else if(auto it=nm.find(key);it!=nm.end())id=it->second;
    if(id<0||id>=Count){error("unknown parameter '"+key+"'");continue;}
    ctxState=p.s;bool ok;double n=resolve(id,val,ok);
    if(!ok||!valid(n)){error(name(id)+" can't be '"+val+"' (e.g. "+hostText(id,0)+" .. "+hostText(id,1)+")");continue;}
    if(point){
      if(!p.m.overlays[point-1].put(id,n)){error(name(id)+" can't morph");continue;}
      p.hasMorph=true;
    }else p.s[id]=stepped(id,n);
  }
  if(!in.eof()||in.bad())error("read error");
  if(parsed.empty())error("no presets found");
  if(bad)return false;
  ps.insert(ps.end(),std::make_move_iterator(parsed.begin()),std::make_move_iterator(parsed.end()));
  return true;
}
static const Preset&find(const std::vector<Preset>&ps,const std::string&n){for(auto&p:ps)if(p.name==n)return p;std::cerr<<"no preset "<<n<<"\n";std::exit(3);}
static int idOf(const std::string&n){auto m=names();return m.at(lower(n));}
static void setText(Preset&p,const std::string&key,const std::string&val){int id=idOf(key);ctxState=p.s;bool ok;double n=resolve(id,val,ok);if(!ok){std::cerr<<key<<" can't be "<<val<<"\n";std::exit(4);}p.s[id]=stepped(id,n);}
static void writeFile(const std::string&f,const std::vector<uint8_t>&b){std::ofstream o(f,std::ios::binary);o.write((const char*)b.data(),b.size());}
static std::shared_ptr<const table::UserTable> store(const table::Converted&c,const std::string&name){return table::prepareUser(c.samples,c.length,c.frames,name,48000,0,c.positions);}
// Spectral summary per frame: brightness (harmonic centroid) so the sweep can be checked without listening.
static std::string sweepSummary(const table::Converted&c){std::ostringstream o;int F=c.frames,L=c.length;
  for(int f=0;f<F;f+=std::max(1,F/8)){const float*x=&c.samples[size_t(f)*L];double num=0,den=0;for(int h=1;h<64;++h){double re=0,im=0;for(int i=0;i<L;i+=1){double ph=2*3.14159265358979*h*i/L;re+=x[i]*std::cos(ph);im-=x[i]*std::sin(ph);}double m=re*re+im*im;num+=h*m;den+=m;}
    char b[48];std::snprintf(b,48,"f%d:%.1f ",f+1,den>0?num/den:0);o<<b;}return o.str();}
int main(int argc,char**argv){
  ctxState=newInstanceState();
  if(argc<3){std::cerr<<"tablebake OUTDIR SPEC...\n";return 1;}
  std::string out=argv[1];std::vector<Preset>ps;for(int i=2;i<argc;++i)if(!parseSpec(argv[i],ps))return 2;
  const double rate=48000;std::ofstream rep(out+"/tables.txt");
  auto finish=[&](const char*tag,const table::Converted&c,const std::string&name,int slot,const std::string&recipe){
    auto u=store(c,name);gUsers.slots[size_t(slot)]=u;writeFile(out+"/"+tag+".wav",table::encodeWave(u->playback,48000));
    rep<<"== "<<name<<"  (USER "<<slot+1<<", slot index "<<slot<<")\n"<<recipe<<"\n"<<c.frames<<" frames x "<<c.length<<" samples; "<<c.details<<"\nbrightness by frame (harmonic centroid): "<<sweepSummary(c)<<"\n\n";
    std::cerr<<name<<": "<<c.frames<<" frames  "<<sweepSummary(c)<<"\n";};
  // 1. Aurora Tape Loop: four panels A-D as keyframes, WAVE morph between their cycles.
  {std::vector<State>keys;for(const char*k:{"AURORA KEY A","AURORA KEY B","AURORA KEY C","AURORA KEY D"})keys.push_back(find(ps,k).s);
    table::KeyframeOptions o;o.frames=64;o.note=48;auto r=table::bakeKeyframeList(keys,gUsers,o);
    finish("aurora-tape",r,"AURORA TAPE",0,"KEYFRAMES: 4 panels (A dark 450 Hz, B LP open 3 kHz, C + PM shimmer 0.12, D + sine fold 20%), C3, 64 frames, WAVE morph, OUTPUT, DC removed. "+r.summary);}
  // 2. Ice Core Sample 7: FREEZE along its own morph diagonal A (0,0) to D (1,1).
  {const auto&p=find(ps,"Ice Core Sample 7");table::BakeOptions o;o.frames=64;o.note=48;o.seconds=4;o.freeze=true;
    auto b=morph::bakeMorph(p.s,gUsers,p.m,o,morph::BakePath{0,0,1,1});
    finish("ice-core",b,"ICE CORE DIAG",1,"MORPH SWEEP along the XY diagonal A(0,0) to D(1,1), FREEZE on, C3, 64 frames over 4 s, OUTPUT, DC removed. Played: "+b.bakeNote);}
  // 3. Nebula Index Pad: 16-frame timeline of a glassy PM bell (EG2 closes the PM index).
  {const auto&p=find(ps,"NEBULA BELL SOURCE");table::BakeOptions o;o.frames=16;o.note=48;o.seconds=2.4;
    auto b=table::bakePatch(p.s,gUsers,o);
    finish("nebula-index",b,"NEBULA INDEX",2,"TIMELINE: glassy PM bell, C3, 16 frames over 0 to 2.4 s, OUTPUT, DC removed (play with VCO1 Frame = STEP). Played: "+b.bakeNote);}
  // Before/after renders of the three presets with their recipe changes.
  struct Swap{const char*name;int slot;const char*frame;};
  Render listening;std::ostringstream index;int ordinal=0;
  for(Swap w:{Swap{"Aurora Tape Loop",0,"MORPH"},Swap{"Ice Core Sample 7",1,"MORPH"},Swap{"Nebula Index Pad",2,"STEP"}}){
    Preset before=find(ps,w.name),after=before;setText(after,"VCO1 Source","USER");setText(after,"VCO1 Slot",std::to_string(w.slot));setText(after,"VCO1 Frame",w.frame);
    ctxState=before.s;const auto b=render(before,48,rate,16,false);
    ctxState=after.s;const auto a=render(after,48,rate,16,false);
    const auto bs=stats(b,rate),as=stats(a,rate);
    if(bs.nan||as.nan){std::cerr<<"Nonfinite audition render: "<<w.name<<"\n";return 5;}
    const double g=auditionGain(bs,as);
    for(int k=0;k<2;++k){
      const auto&clip=k?a:b;const auto&st=k?as:bs;const char*label=k?" AFTER":" BEFORE";
      if(!listening.l.empty()){
        const size_t gap=size_t(rate*.5);
        listening.l.resize(listening.l.size()+gap,0);listening.r.resize(listening.r.size()+gap,0);
      }
      index<<++ordinal<<". "<<timestamp(listening.l.size(),rate)<<" "<<w.name<<label<<"\n";
      appendAudition(listening,clip,g);
      rep<<w.name<<label<<"  raw mid rms "<<db(st.rms)<<" dBFS  raw peak "<<db(st.peak)<<" dBFS  bright "<<int(st.centroid)<<" Hz\n";
    }
    rep<<"RMS delta (after - before): "<<db(as.rms)-db(bs.rms)
      <<" dB; shared listening gain: "<<db(g)<<" dB\n\n";
  }
  wav(out+"/listening.wav",listening,rate,1);
  rep<<"Listening file index (before/after pairs, identical gain within each pair):\n"<<index.str();
  return 0;}
