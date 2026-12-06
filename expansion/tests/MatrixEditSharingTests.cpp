// GPL-2.0-or-later. Private-path census, not a cycle benchmark.
#include "Core.h"
#include "MatrixEditReference.h"
#include "CpuAuditAffinity.h"
#include <fstream>
#include <filesystem>
#include <iostream>
#include <memory>
namespace xs{struct DspValidationProbe{
 template<class E>static void before(const E&e,long long*c){if(e.changed){c[11]++;for(const auto&g:e.groups)if(g.noteShared)c[12]++;}}
 template<class E>static size_t voiceBytes(const E&e){return sizeof(e.pool[0]);}
 template<class E>static void inject(E&e,int kind){if(kind==0)e.pool[0].highFilter[0]=std::numeric_limits<float>::quiet_NaN();else e.pool[1].phase[0]=std::numeric_limits<float>::quiet_NaN();}
 template<class E>static unsigned faults(const E&e){return e.numericalFaults;}
 template<class E>static void inspect(const E&e,long long*c){
  c[0]+=e.activeVoices();c[1]+=e.steals;c[2]+=e.sharedDirectionControl;c[3]+=e.liveNoteSharingSafe;
  for(int g=0;g<std::min(e.groupLimit,e.renderGroups());++g){auto&v=e.pool[g*e.groupSize];auto&group=e.groups[g];if(!group.active)continue;
   c[4]++;c[5]+=group.noteShared;c[6]+=group.sharingDelay>0;c[7]+=v.topology.remaining>0;c[8]+=group.noteShared&&e.fullBatchReady(g*e.groupSize,v);
   int paths=0;for(auto w:v.topology.weights)paths+=w!=0;c[9]+=paths;
  }
  for(auto&r:e.retirePool)c[10]+=r.count;
 }
};}
int main(int argc,char**argv){try{if(argc!=3)throw std::runtime_error("preset output");cpuAudit::pin();_mm_setcsr(_mm_getcsr()|0x8040);std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
 std::ifstream in(argv[1],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(in),{}};xs::State state;xs::table::Document doc;if(!xs::decodeDocument(bytes.data(),bytes.size(),state,doc))throw std::runtime_error("decode");int slot=-1;for(int s=0;s<12;++s)if(xs::effectiveSource(state,s)&&xs::routeDestination(state,s)==21)slot=s;if(slot<0)throw std::runtime_error("Direction route");
 for(int id=0;id<xs::Count;++id){bool scan=false;for(int s=0;s<12;++s)scan|=id==xs::matrixId(s,2);int s=xs::matrixSlot(id);if(scan!=(s>=0&&id==xs::matrixId(s,2)))throw std::runtime_error("amount-ID dispatch differs");}
 const char*names[]={"stable_original","release_only","amount_nonzero60","amount_cross60","amount_zero_hold","release_and_amount60","amount_nonzero15","amount_cross15"};
 for(int scene=0;scene<8;++scene){auto baseline=std::make_unique<xs::MatrixEditReference>();auto e=std::make_unique<xs::Engine>();baseline->setAssets(&xs::table::factoryBank(),&doc);baseline->state=state;baseline->reset(48000);baseline->transport(125,true,0,true,true);e->setAssets(&xs::table::factoryBank(),&doc);e->state=state;e->reset(48000);e->transport(125,true,0,true,true);
  if(scene==0)std::cout<<"reference_bytes="<<sizeof(*baseline)<<" candidate_bytes="<<sizeof(*e)<<" voice_bytes="<<xs::DspValidationProbe::voiceBytes(*e)<<std::endl;
  std::ofstream csv(out/(std::string(names[scene])+".csv"));csv<<"sample,member_samples,steal_sum,direction_frames,safe_frames,group_samples,shared_group_samples,settle_group_samples,topology_group_samples,batch_ready_groups,topology_path_samples,retirement_member_samples,prepare_frames,materialized_groups\n";
  constexpr int rate=48000,block=512,total=4*rate;int nextChord=0,nextOff=rate/8,nextEdit=rate/2,editCount=0,chord=0;long long counts[13]{};
  double blockAmount=state[xs::matrixId(slot,2)],blockRelease=state[12],targetAmount=blockAmount,targetRelease=blockRelease;int point=-1;
  for(int frame=0;frame<total;++frame){
   if(frame%block==0){baseline->transport(125,true,frame*125./(60*rate),true,true);e->transport(125,true,frame*125./(60*rate),true,true);blockAmount=baseline->state[xs::matrixId(slot,2)];blockRelease=baseline->state[12];point=-1;
    if(nextEdit<frame+block&&nextEdit<3*rate){point=nextEdit-frame;double t=double(editCount%120)/119.;targetRelease=.8+.2*t;targetAmount=scene==2||scene==6?.55+.4*t:scene==4?(editCount%60<20?.5:.9):.1+.8*t;++editCount;nextEdit+=rate/((scene==6||scene==7)?15:60);}}
   auto events=[&](auto&engine){if(point>=0&&frame%block<=point){double t=double(frame%block+1)/(point+1);if(scene==1||scene==5)engine.set(12,frame%block==point?targetRelease:blockRelease+(targetRelease-blockRelease)*t);if(scene>=2)engine.set(xs::matrixId(slot,2),frame%block==point?targetAmount:blockAmount+(targetAmount-blockAmount)*t);}
    if(frame==nextChord&&nextChord<3*rate)for(int n=0;n<4;++n)engine.note(60+n*4,true,100.f/127,chord*4+n);
    if(frame==nextOff&&nextOff<3*rate+rate/8){int id=(nextOff-rate/8)/11520;for(int n=0;n<4;++n)engine.note(60+n*4,false,0,id*4+n);}};
   events(*baseline);events(*e);
   if(frame==nextChord&&nextChord<3*rate){++chord;nextChord+=11520;}
   if(frame==nextOff&&nextOff<3*rate+rate/8)nextOff+=11520;
   xs::DspValidationProbe::before(*baseline,counts);baseline->next();e->next();float a=baseline->outputLeft(),b=e->outputLeft(),ar=baseline->outputRight(),br=e->outputRight();if(std::memcmp(&a,&b,4)||std::memcmp(&ar,&br,4)){std::cerr<<"scene="<<scene<<" frame="<<frame<<" old="<<a<<" new="<<b<<std::endl;throw std::runtime_error("trial stereo differs");}
   xs::DspValidationProbe::inspect(*baseline,counts);if(frame%block==block-1||frame==total-1){csv<<frame;for(auto&c:counts){csv<<','<<c;c=0;}csv<<'\n';}
  }std::cout<<"PASS path census "<<names[scene]<<std::endl;
 }
 int denseCases=0;
 for(int rate:{48000,96000})for(int unison:{1,2,4,8})for(int reader=0;reader<3;++reader)for(bool direction:{false,true}){
  auto old=std::make_unique<xs::MatrixEditReference>();auto now=std::make_unique<xs::Engine>();
  auto init=[&](auto&engine){engine.setAssets(&xs::table::factoryBank(),&doc);engine.state=state;engine.state[xs::Unison]=(unison==1?0:unison==2?1:unison==4?2:3)/3.;for(int o=0;o<2;++o)engine.state[xs::oscParam(o,4)]=reader/2.;engine.reset(rate);engine.transport(125,true,0,true,true);for(int n=0;n<16;++n)engine.note(48+n,true,.7f,n+1);};init(*old);init(*now);
  for(int frame=0;frame<8192;++frame){
   auto edits=[&](auto&engine){engine.set(12,.8+.2*(frame%137)/136.);engine.set(xs::matrixId(slot,2),direction?.1+.8*(frame%137)/136.:.5);
    if(frame%61==0)engine.set(22,(frame%997)/996.);
    if(frame%71==0)engine.set(21,.2+.8*(frame%991)/990.);
    if(frame==1000)engine.set(xs::ExpandedDestinationFirst+slot,0);
    if(frame==1100)engine.set(xs::ExpandedDestinationFirst+slot,22./41);
    if(frame==1500)engine.set(xs::XMode,.5);
    if(frame==1600)engine.set(xs::XDepth,.6);
    if(frame==1900)engine.set(27,1);
    if(frame==2100)engine.setAssets(&xs::table::factoryBank(),&doc);
    if(frame==2300)engine.set(xs::XMode,1);
    if(frame==2500)engine.set(xs::Unison,unison==8?0:1);
    if(frame==2800)engine.set(xs::Unison,(unison==1?0:unison==2?1:unison==4?2:3)/3.);
    if(frame==3100)engine.allOff();
    if(frame==3700)for(int n=0;n<20;++n)engine.note(48+n,true,.8f,100+n);
    if(frame==4101)xs::DspValidationProbe::inject(engine,reader%2);
    if(frame==4300){engine.reset(rate);engine.note(60,true,.8f,900);}
   };edits(*old);edits(*now);old->next();now->next();float al=old->outputLeft(),ar=old->outputRight(),bl=now->outputLeft(),br=now->outputRight();if(!std::isfinite(al)||!std::isfinite(ar)||std::memcmp(&al,&bl,4)||std::memcmp(&ar,&br,4)||xs::DspValidationProbe::faults(*old)!=xs::DspValidationProbe::faults(*now)){std::cerr<<"dense rate="<<rate<<" U="<<unison<<" reader="<<reader<<" direction="<<direction<<" frame="<<frame<<std::endl;throw std::runtime_error("dense stereo/fault differs");}
  }++denseCases;
 }
 std::cout<<"PASS "<<denseCases<<" dense edit scenes; U1/U2/U4/U8, 48/96k, HOLD/LINEAR/BAND, Direction active/inactive, resonance/cutoff edits, PM/FM/sync, zero crossings, route extensions, asset change, release, stealing, live Unison, reset"<<std::endl;
 return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
