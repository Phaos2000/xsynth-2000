// GPL-2.0-or-later. Actual-DLL OFF exactness, new distortion/state/automation/cost.
#define main unused_performance_main
#include "ProductionHostPerformance.cpp"
#undef main
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
void edit(ParameterChanges&c,int id,int offset,double value){int32 i=0;c.addParameterData(xs::hostId(id),i)->addPoint(offset,value,i);}
int main(int argc,char**argv){try{
 require(argc==4,"current DLL,approved DLL,output directory");std::filesystem::path out=argv[3];std::filesystem::create_directories(out);
 Module current(argv[1]),approved(argv[2]);Runtime a(current),b(approved),dry(current);
 auto controller=[](Module&m){PClassInfo info{};require(m.factory->getClassInfo(1,&info)==kResultOk,"controller class");IEditController*c=nullptr;require(m.factory->createInstance(info.cid,IEditController::iid.toTUID(),reinterpret_cast<void**>(&c))==kResultOk,"controller instance");require(c->initialize(&m.host)==kResultOk,"controller initialize");return c;};
 auto*now=controller(current);auto*old=controller(approved);require(now->getParameterCount()==xs::HostParameterCount&&old->getParameterCount()==196,"parameter count");
 for(int i=0;i<196;++i){ParameterInfo x{},y{};require(now->getParameterInfo(i,x)==kResultOk&&old->getParameterInfo(i,y)==kResultOk,"parameter info");
  bool defaults=x.id==xs::hostId(23)?(x.defaultNormalizedValue==.5&&y.defaultNormalizedValue==.25):x.defaultNormalizedValue==y.defaultNormalizedValue;
  require(x.id==y.id&&x.stepCount==y.stepCount&&defaults&&x.flags==y.flags&&!std::memcmp(x.title,y.title,sizeof x.title),"existing host parameter metadata changed outside approved AMP default");}
 for(int id:{xs::DistDrive,xs::DistMix})for(double n:{0.,.5,1.}){require(now->normalizedParamToPlain(xs::hostId(id),n)==n*100&&now->plainParamToNormalized(xs::hostId(id),n*100)==n,"new percentage plain conversion");String128 text{};require(now->getParamStringByValue(xs::hostId(id),n,text)==kResultOk,"new percentage string");double parsed=-1;require(now->getParamValueByString(xs::hostId(id),text,parsed)==kResultOk&&parsed==n,"new percentage parse");}
 for(int m=0;m<11;++m){String128 text{};double parsed=-1;require(now->getParamStringByValue(xs::hostId(xs::DistMode),m/10.,text)==kResultOk&&now->getParamValueByString(xs::hostId(xs::DistMode),text,parsed)==kResultOk&&parsed==m/10.,"new mode name/order mapping");}
 for(double n:{.5,1.}){require(now->setParamNormalized(xs::hostId(xs::VoicesExtension),n)==kResultOk,"voice extension controller edit");double legacy=now->getParamNormalized(xs::hostId(xs::Voices));require(now->setParamNormalized(xs::hostId(xs::Voices),legacy)==kResultOk&&now->getParamNormalized(xs::hostId(xs::VoicesExtension))==0,"repeated historical controller automation retained voice override");}
 now->terminate();now->release();old->terminate();old->release();
 std::ofstream csv(out/"actual-dll-cost.csv");csv<<"kind,sr,block,unison,source,mode,place,baseline_median_us,candidate_median_us,candidate_p95_us,candidate_worst_us,delta_percent,latency_samples\n";
 int legacy=0,feature=0;uint64_t exactFrames=0;
 DWORD_PTR mask=0,system=0;require(GetProcessAffinityMask(GetCurrentProcess(),&mask,&system)&&mask,"callback affinity query");require(SetThreadAffinityMask(GetCurrentThread(),mask&(~mask+1))!=0,"callback affinity pin");
 for(double n:{.5,1.}){auto s=stateFor(0,16,2);s[xs::Voices]=.6;s[xs::VoicesExtension]=n;a.configure(s,48000,64,4);MemoryStream saved;require(a.component->getState(&saved)==kResultOk,"voice extension save");xs::State loaded;xs::table::Document assets;require(xs::decodeDocument(reinterpret_cast<uint8_t*>(saved.getData()),saved.getSize(),loaded,assets)&&loaded[xs::VoicesExtension]==n,"voice extension state lost");ParameterChanges changes;edit(changes,xs::Voices,17,.6);a.process(&changes);MemoryStream after;require(a.component->getState(&after)==kResultOk&&xs::decodeDocument(reinterpret_cast<uint8_t*>(after.getData()),after.getSize(),loaded,assets)&&loaded[xs::VoicesExtension]==0,"historical actual-DLL automation did not clear voice extension");}
 for(int sr:{48000,96000})for(int block:{64,512})for(int u:{1,2,4,8})for(int source:{0,3,7}){
  auto s=stateFor(source,16,2);s[xs::Voices]=1;s[xs::Unison]=(u==1?0:u==2?1:u==4?2:3)/3.;s[xs::VcfRoute]=.5;s[23]=.03;
  a.configure(s,sr,block,4);b.configure(s,sr,block,4);std::vector<double>x,y;
  for(int i=0;i<33;++i){if(i&1){y.push_back(a.process());x.push_back(b.process());}else{x.push_back(b.process());y.push_back(a.process());}
   for(int n=0;n<block;++n)require(a.left[n]==b.left[n]&&a.right[n]==b.right[n],"OFF differs from approved DLL");exactFrames+=block;}
  auto p=stats(x),q=stats(y);require(a.processor->getLatencySamples()==b.processor->getLatencySamples(),"distortion OFF changed latency");
  csv<<"legacy_off,"<<sr<<','<<block<<','<<u<<','<<source<<",0,1,"<<p.median<<','<<q.median<<','<<q.p95<<','<<q.worst<<','<<100*(q.median/p.median-1)<<','<<a.processor->getLatencySamples()<<'\n';++legacy;
 }
 for(int sr:{48000,96000})for(int block:{64,512})for(int u:{1,8})for(int mode=1;mode<xs::distortion::ModeCount;++mode)for(int place:{0,1}){
  auto s=stateFor(mode%2?0:3,16,2);s[xs::Voices]=1;s[xs::Unison]=u==8?1:0;s[xs::VcfRoute]=((mode-1)%5)/4.;s[xs::DistMode]=mode/10.;s[xs::DistDrive]=.65;s[xs::DistMix]=.7;s[xs::DistPlace]=place;s[23]=.03;
  auto bypass=s;bypass[xs::DistMode]=0;a.configure(s,sr,block,4);dry.configure(bypass,sr,block,4);std::vector<double>x,y;
  for(int i=0;i<33;++i){if(i&1){y.push_back(a.process());x.push_back(dry.process());}else{x.push_back(dry.process());y.push_back(a.process());}}
  auto p=stats(x),q=stats(y);require(a.processor->getLatencySamples()==dry.processor->getLatencySamples(),"distortion added latency");
  csv<<"enabled,"<<sr<<','<<block<<','<<u<<','<<(mode%2?0:3)<<','<<mode<<','<<place<<','<<p.median<<','<<q.median<<','<<q.p95<<','<<q.worst<<','<<100*(q.median/p.median-1)<<','<<a.processor->getLatencySamples()<<'\n';
  // Identical current DLL instances for event timing/state/reset determinism.
  dry.configure(s,sr,block,4);a.configure(s,sr,block,4);
  for(int start=0;start<4096;start+=block){ParameterChanges changes;
   for(int at:{17,311,1001,2003,3007})if(at>=start&&at<start+block){edit(changes,xs::DistDrive,at-start,(at%3)/2.);edit(changes,xs::DistPlace,at-start,(at/2)%2);edit(changes,xs::DistMode,at-start,((mode+at)%11)/10.);}
   a.process(&changes);dry.process(&changes);for(int n=0;n<block;++n)require(a.left[n]==dry.left[n]&&a.right[n]==dry.right[n],"new event nondeterminism");}
  MemoryStream saved;require(a.component->getState(&saved)==kResultOk,"new state save");xs::State restored;xs::table::Document assets;
  require(xs::decodeDocument(reinterpret_cast<uint8_t*>(saved.getData()),saved.getSize(),restored,assets),"new state decode");
  require(restored[xs::DistDrive]==.5&&restored[xs::DistMix]==.7&&restored[xs::DistPlace]==1&&restored[xs::DistMode]==((mode+3007)%11)/10.,"new serialized parameter value lost");++feature;
 }
 int bandUser=0;xs::table::Document user;std::vector<float> pcm(128*4);for(int frame=0;frame<4;++frame)for(int n=0;n<128;++n)pcm[frame*128+n]=float(.5*std::sin(2*xs::Pi*n/128)+.15*frame/3.*std::sin(2*xs::Pi*5*n/128));user.slots[0]=xs::table::prepareUser(std::move(pcm),128,4,"ORIGINAL REGRESSION TABLE");
 for(int sr:{48000,96000})for(int source:{7,9})for(int mode=1;mode<xs::distortion::ModeCount;++mode)for(int place:{0,1}){auto s=stateFor(source,16,2);s[xs::Voices]=1;s[xs::Unison]=1;s[xs::VcfRoute]=.5;s[xs::DistMode]=mode/10.;s[xs::DistDrive]=.65;s[xs::DistMix]=.7;s[xs::DistPlace]=place;s[23]=.03;const auto&assets=source==9?user:xs::table::Document{};a.configure(s,sr,64,4,assets);dry.configure(s,sr,64,4,assets);for(int block=0;block<8;++block){a.process();dry.process();for(int n=0;n<64;++n)require(a.left[n]==dry.left[n]&&a.right[n]==dry.right[n],"enabled BAND/USER distortion nondeterminism");}++bandUser;}
 for(int order:{0,1}){auto s=stateFor(0,16,2);s[xs::Voices]=.6;a.configure(s,48000,64,4);ParameterChanges c;if(order){edit(c,xs::Voices,17,.6);edit(c,xs::VoicesExtension,17,1);}else{edit(c,xs::VoicesExtension,17,1);edit(c,xs::Voices,17,.6);}a.process(&c);MemoryStream saved;xs::State decoded;xs::table::Document assets;require(a.component->getState(&saved)==kResultOk&&xs::decodeDocument(reinterpret_cast<uint8_t*>(saved.getData()),saved.getSize(),decoded,assets)&&decoded[xs::VoicesExtension]==0,"simultaneous historical voice automation precedence depends on queue order");}
 require(bool(csv),"measurement write");std::ofstream summary(out/"RESULT.json");summary<<"{\"legacy_exact_cases\":"<<legacy<<",\"legacy_exact_stereo_frames\":"<<exactFrames<<",\"new_actual_dll_cases\":"<<feature<<",\"band_user_cases\":"<<bandUser<<",\"voice_extension_cases\":4,\"oversampling\":false}";
 std::cout<<"PASS actual DLL: "<<legacy<<" approved-OFF exact cases / "<<exactFrames<<" stereo frames; "<<feature<<" new state/automation/cost cases; "<<bandUser<<" enabled BAND/USER cases; no additional latency\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
