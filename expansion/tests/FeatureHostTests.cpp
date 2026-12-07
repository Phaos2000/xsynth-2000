// GPL-2.0-or-later. New features through the actual DLL; no reference regeneration.
#define main unused_performance_entry
#include "ProductionHostPerformance.cpp"
#undef main
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
struct ClockReply: IConnectionPoint{
 uint32 refs=1;double tempo=0,rate=0;int replies=0;
 tresult PLUGIN_API queryInterface(const TUID id,void**object)override{if(FUnknownPrivate::iidEqual(id,IConnectionPoint::iid)||FUnknownPrivate::iidEqual(id,FUnknown::iid)){*object=static_cast<IConnectionPoint*>(this);addRef();return kResultOk;}*object=nullptr;return kNoInterface;}
 uint32 PLUGIN_API addRef()override{return ++refs;}uint32 PLUGIN_API release()override{return --refs;}
 tresult PLUGIN_API connect(IConnectionPoint*)override{return kResultOk;}tresult PLUGIN_API disconnect(IConnectionPoint*)override{return kResultOk;}
 tresult PLUGIN_API notify(IMessage*m)override{require(m&&!strcmp(m->getMessageID(),"XsynthClockReply"),"clock reply identity");require(m->getAttributes()->getFloat("tempo",tempo)==kResultOk&&m->getAttributes()->getFloat("rate",rate)==kResultOk,"clock reply fields");++replies;return kResultOk;}
};
double render(Runtime&r,ParameterChanges*changes=nullptr,EventList*events=nullptr){
 r.data.inputParameterChanges=changes;r.data.inputEvents=events;auto start=std::chrono::steady_clock::now();require(r.processor->process(r.data)==kResultOk,"feature process");double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();r.data.inputEvents=nullptr;
 for(int i=0;i<r.data.numSamples;++i)require(std::isfinite(r.left[i])&&std::isfinite(r.right[i]),"nonfinite stereo output");return us;
}
void point(ParameterChanges&c,int id,int offset,double value){int32 index=0;c.addParameterData(xs::hostId(id),index)->addPoint(offset,value,index);}
void noteOff(EventList&e,int pitch){Event n{};n.type=Event::kNoteOffEvent;n.sampleOffset=19;n.noteOff.pitch=int16(pitch);n.noteOff.noteId=pitch-48;e.addEvent(n);}
int main(int argc,char**argv){try{require(argc==4,"current DLL,accepted DLL,output directory required");std::filesystem::path out=argv[3];std::filesystem::create_directories(out);Module current(argv[1]),accepted(argv[2]);Runtime a(current),b(accepted);ProcessContext context{};context.state=ProcessContext::kTempoValid|ProcessContext::kPlaying;context.tempo=125;a.data.processContext=b.data.processContext=&context;
 int exact=0;uint64_t stereoSamples=0;
 for(int sr:{48000,96000})for(int block:{64,128})for(int u:{1,2,4,8})for(int source:{0,3,7})for(int loop:{0,1,2}){
  auto s=stateFor(source,16,2);s[xs::Unison]=(u==1?0:u==2?1:u==4?2:3)/3.;s[xs::Voices]=1;s[xs::Loop2]=loop/2.;s[18]=.2;s[20]=.05;s[23]=.05;a.configure(s,sr,block,4);b.configure(s,sr,block,4);
  for(int start=0;start<8192;start+=block){ParameterChanges changes;EventList events;
   if(start==1024){point(changes,21,7,.15);point(changes,22,31,.9);point(changes,xs::Width,23,.7);}
   if(start==2048){point(changes,xs::XMode,3,.5);point(changes,xs::XDepth,9,.2);point(changes,xs::XDirection,37,1);}
   if(start==4096)for(int n=48;n<52;++n)noteOff(events,n);
   render(a,&changes,&events);render(b,&changes,&events);require(!std::memcmp(a.left.data(),b.left.data(),block*sizeof(float))&&!std::memcmp(a.right.data(),b.right.data(),block*sizeof(float)),"actual DLL legacy stereo audio changed");stereoSamples+=block;
  }++exact;
 }
 // Appended parameter round-trip, sample-offset automation, dense route edits and deterministic reset.
 int featureCases=0;
 for(int sr:{48000,96000})for(int block:{64,128})for(int route=0;route<5;++route)for(int policy=0;policy<4;++policy){Runtime x(current),y(current);auto s=stateFor(3,16,2);s[xs::Unison]=1;s[xs::Voices]=1;s[xs::Loop2]=1;s[xs::Eg2Sync]=policy/3.;s[xs::Eg2Rate]=4./9;s[xs::VcfRoute]=route/4.;s[xs::VcfBCutoff]=.18;s[xs::VcfBResonance]=.99;s[xs::VcfBType]=1./3;s[xs::VcfBSlope]=1;s[xs::BFilterRouteFirst]=.5;s[xs::matrixId(0)]=.1;s[xs::matrixId(0,2)]=.6;x.data.processContext=y.data.processContext=&context;x.configure(s,sr,block,4);y.configure(s,sr,block,4);
  for(int start=0;start<8192;start+=block){ParameterChanges changes;EventList events;
   if(start<2048)for(int offset=0;offset<block;offset+=13){point(changes,xs::VcfRoute,offset,((start+offset)/13%5)/4.);point(changes,xs::VcfBCutoff,offset,.05+.3*((start+offset)%97)/96.);}
   if(start==2048){point(changes,xs::Eg2Sync,17,2./3);point(changes,xs::Eg2Rate,33,6./9);point(changes,xs::VcfBType,41,1);}
   if(start==4096)for(int n=48;n<52;++n)noteOff(events,n);
   render(x,&changes,&events);render(y,&changes,&events);require(!std::memcmp(x.left.data(),y.left.data(),block*sizeof(float))&&!std::memcmp(x.right.data(),y.right.data(),block*sizeof(float)),"new-feature DLL determinism");
  }
  MemoryStream saved;require(x.component->getState(&saved)==kResultOk,"feature saved state");xs::State restored;xs::table::Document assets;require(xs::decodeDocument(reinterpret_cast<uint8_t*>(saved.getData()),saved.getSize(),restored,assets),"new state decode");require(restored[xs::VcfBResonance]==s[xs::VcfBResonance]&&restored[xs::BFilterRouteFirst]==s[xs::BFilterRouteFirst],"new parameter state lost");++featureCases;
 }
 int partitions=0;
 for(int sr:{48000,96000})for(int route=0;route<5;++route)for(int policy:{1,2,3}){
  std::vector<float>reference;
  for(int block:{1,37,64,128}){Runtime r(current);auto s=stateFor(3,16,2);s[xs::Unison]=1;s[xs::Voices]=1;s[xs::Width]=.5;s[xs::LfoPhase]=.5;s[xs::Loop2]=1;s[xs::Eg2Sync]=policy/3.;s[xs::Eg2Rate]=7./9;s[xs::VcfRoute]=route/4.;s[xs::VcfBCutoff]=.2;s[xs::VcfBResonance]=.8;r.data.processContext=&context;s[20]=.02;s[xs::matrixId(0)]=.3;s[xs::matrixId(0,2)]=.55;s[xs::BFilterRouteFirst]=.5;r.configure(s,sr,16,0);std::vector<float>audio;audio.reserve(8192);
   for(int start=0;start<4096;start+=block){r.data.numSamples=std::min(block,4096-start);ParameterChanges changes;EventList events;auto edit=[&](int at,int id,double value){if(at>=start&&at<start+r.data.numSamples)point(changes,id,at-start,value);};
    if(!start)for(int n=0;n<4;++n){Event note{};note.type=Event::kNoteOnEvent;note.noteOn.pitch=int16(48+n);note.noteOn.noteId=n;note.noteOn.velocity=.7f;events.addEvent(note);}
    // Explicit sample anchors make the continuous automation curve identical
    // across buffers; a lone future point would intentionally interpolate
    // from each buffer start under the existing VST3 convention.
    for(int offset=0;offset<r.data.numSamples;++offset)point(changes,xs::VcfBCutoff,offset,start+offset<529?.2:.35);edit(900,xs::VcfBType,2./3);edit(1271,xs::VcfRoute,((route+1)%5)/4.);edit(2049,xs::Eg2Sync,(policy%3+1)/3.);edit(2543,xs::Eg2Rate,6./9);
    if(3001>=start&&3001<start+r.data.numSamples)for(int n=0;n<4;++n){Event off{};off.type=Event::kNoteOffEvent;off.sampleOffset=3001-start;off.noteOff.pitch=int16(48+n);off.noteOff.noteId=n;events.addEvent(off);}
    render(r,&changes,&events);for(int n=0;n<r.data.numSamples;++n){audio.push_back(r.left[n]);audio.push_back(r.right[n]);}
   }
   if(block==1)reference=audio;else if(reference.size()!=audio.size()||std::memcmp(reference.data(),audio.data(),audio.size()*sizeof(float))){for(size_t i=0;i<std::min(reference.size(),audio.size());++i)if(reference[i]!=audio[i]){std::cerr<<"partition sr="<<sr<<" route="<<route<<" policy="<<policy<<" block="<<block<<" frame="<<i/2<<" channel="<<i%2<<" expected="<<reference[i]<<" actual="<<audio[i]<<"\n";break;}throw std::runtime_error("new feature block partition audio changed");}++partitions;
  }
 }
 {
  IConnectionPoint*connection=nullptr;
  require(a.component->queryInterface(IConnectionPoint::iid.toTUID(),reinterpret_cast<void**>(&connection))==kResultOk,"clock connection");
  ClockReply reply;require(connection->connect(&reply)==kResultOk,"clock receiver connect");
  HostMessage request;request.setMessageID("XsynthClockRequest");
  require(connection->notify(&request)==kResultOk&&reply.replies==1&&reply.tempo==125&&reply.rate==96000,"processor clock telemetry");
  context.tempo=std::numeric_limits<double>::quiet_NaN();render(a);
  require(connection->notify(&request)==kResultOk&&reply.replies==2&&reply.tempo==125,"clock fallback lost last valid BPM");
  context.state=ProcessContext::kPlaying;context.tempo=943;
  context.projectTimeMusic=std::numeric_limits<double>::quiet_NaN();
  context.barPositionMusic=std::numeric_limits<double>::infinity();render(a);
  require(connection->notify(&request)==kResultOk&&reply.replies==3&&reply.tempo==125,"unavailable tempo reached clock telemetry");
  a.data.processContext=nullptr;render(a);
  require(connection->notify(&request)==kResultOk&&reply.replies==4&&reply.tempo==125,"missing context reset clock telemetry");
  context.state=ProcessContext::kTempoValid;context.tempo=137;a.data.processContext=&context;render(a);
  require(connection->notify(&request)==kResultOk&&reply.replies==5&&reply.tempo==137,"valid tempo after missing context");
  connection->disconnect(&reply);connection->release();
 }
 std::ofstream summary(out/"actual-dll-equivalence.txt");summary<<"PASS legacy cases="<<exact<<" stereo sample frames="<<stereoSamples<<" new feature cases="<<featureCases<<" partitions="<<partitions<<"; actual clock reply and last-valid-BPM fallback\n";require(bool(summary),"summary write");std::cout<<"PASS actual DLL legacy cases="<<exact<<" exact stereo frames="<<stereoSamples<<" feature automation/state cases="<<featureCases<<" partitions="<<partitions<<" clock telemetry/fallback\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
