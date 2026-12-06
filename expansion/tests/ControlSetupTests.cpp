// GPL-2.0-or-later. Compare optimized and full control paths sample-for-sample.
#include "Core.h"
#include <fstream>
#include <memory>
#include <iostream>
namespace xs {struct DspValidationProbe{
 static void full(Engine&e){if(e.changed)e.prepare();if(e.noteSharingEnabled){e.unshareNotes();e.noteSharingEnabled=false;}e.globalXmodOnly=e.globalPositionOnly=false;}
 static float raw(const Engine&e){return e.preOutputLeft;}
 static bool positionEligible(const Engine&e){if(!e.globalPositionOnly)return false;for(const auto&v:e.pool)if(v.active&&v.control&&!v.modSmoothing&&v.controlDestinations==e.routeDestinations)return true;return false;}
};}
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
int main(int argc,char**argv){try{check(argc==2||argc==3,"preset path required [pitch fixture]");std::ifstream f(argv[1],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(f),{}};xs::State s;xs::table::Document d;check(xs::decodeDocument(bytes.data(),bytes.size(),s,d),"fixture decode");
 double maxDifference=0;size_t samples=0,positionEligibleFrames=0;
 for(int source:{1,11,12,13})for(bool edits:{false,true}){
  auto a=std::make_unique<xs::Engine>(),b=std::make_unique<xs::Engine>();for(auto*e:{a.get(),b.get()}){e->setAssets(&xs::table::factoryBank());e->state=s;e->state[xs::Unison]=1;e->state[xs::matrixId(0)]=0;e->state[xs::SourceExtensionFirst]=(source==1?0:source-10)/3.;if(source==1)e->state[xs::matrixId(0)]=1./10;e->reset(48000);e->transport(125,true,0,true,true);for(int note:{48,52,55,59})e->note(note,true,.7f,note);}
  for(int n=0;n<144000;++n){if(edits&&n%173==0)for(auto*e:{a.get(),b.get()}){e->set(21,.4+.5*((n/173)%5)/4.);e->set(xs::MasterTune,.45+.1*((n/173)%3)/2.);e->set(xs::Velocity1,((n/173)%5)/4.);e->set(10,.7+.2*((n/173)%3)/2.);e->set(5,((n/173)%4)/100.);e->set(14,((n/173)%3)/10.);e->set(6,((n/173)%2)/100.);e->set(22,((n/173)%4)/10.);}
   xs::DspValidationProbe::full(*b);a->next();b->next();double difference=std::max(std::abs(double(xs::DspValidationProbe::raw(*a))-xs::DspValidationProbe::raw(*b)),std::abs(double(a->outputRight())-b->outputRight()));maxDifference=std::max(maxDifference,difference);check(difference==0,"optimized control changed audio");++samples;
  }
 }
 {xs::State pitchState=s;xs::table::Document pitchAssets;
  if(argc==3){std::ifstream pitchFile(argv[2],std::ios::binary);std::vector<uint8_t>pitchBytes{std::istreambuf_iterator<char>(pitchFile),{}};check(xs::decodeDocument(pitchBytes.data(),pitchBytes.size(),pitchState,pitchAssets),"pitch fixture decode");}
  else {std::vector<float>pcm(2048*16);for(int frame=0;frame<16;++frame)for(int i=0;i<2048;++i)pcm[frame*2048+i]=float(.5*std::sin(2*xs::Pi*i/2048)+frame/75.*std::sin(14*xs::Pi*i/2048));pitchAssets.slots[0]=xs::table::prepareUser(std::move(pcm),2048,16,"ORIGINAL PITCH CPU FIXTURE");pitchState[xs::oscParam(0,0)]=1;pitchState[xs::oscParam(0,2)]=0;pitchState[xs::Unison]=1;pitchState[xs::VoiceMode]=1;pitchState[xs::Voices]=1;pitchState[12]=.93;}
  for(int source:{1,11,12,13})for(int destination:{42,43,44}){
   auto a=std::make_unique<xs::Engine>(),b=std::make_unique<xs::Engine>();double rate=source==12?96000:48000;
   for(auto*e:{a.get(),b.get()}){e->setAssets(&xs::table::factoryBank(),&pitchAssets);e->state=pitchState;for(int i=0;i<xs::MatrixSlots;++i)e->state[xs::matrixId(i)]=e->state[xs::SourceExtensionFirst+i]=e->state[xs::PositionRouteFirst+i]=0;
    for(int r=0;r<3;++r){e->state[xs::matrixId(r)]=source==1?.1:0;e->state[xs::SourceExtensionFirst+r]=source==1?0:(source-10)/3.;e->state[xs::matrixId(r,1)]=0;e->state[xs::PositionRouteFirst+r]=((destination==44?(r==2?43:42):destination)-41)/2.;e->state[xs::ExpandedDestinationFirst+r]=0;e->state[xs::DetuneRouteFirst+r]=0;e->state[xs::matrixId(r,2)]=r==1?.34:.83;}
    e->state[xs::Width]=.7;e->reset(rate);e->transport(125,true,0,true,true);for(int note:{60,64,67,72})e->note(note,true,.7f,note);
   }
   for(int n=0;n<24000;++n){for(auto*e:{a.get(),b.get()}){
     if(n%128==0)e->transport(125,true,n*125./(60*rate),true,true);
     if(n%173==0){int tick=n/173;e->set(21,.4+.5*(tick%5)/4.);e->set(xs::MasterTune,.45+.1*(tick%3)/2.);e->set(xs::Keytrack,(tick%3)/2.);e->set(xs::Velocity1,(tick%5)/4.);e->set(14,(tick%3)/10.);e->set(6,(tick%2)/100.);e->set(5,(tick%4)/100.);e->set(22,(tick%4)/10.);e->set(xs::Curve1,(tick%3)/2.);e->set(xs::Curve2,((tick+1)%3)/2.);e->set(xs::oscParam(0,4),(tick%3)/2.);e->set(xs::matrixId(1,2),(tick%5)/4.);}
     // Exercise route removal, unsupported destinations, per-voice sources,
     // and re-entry while existing control-step tails are still smoothing.
     if(n==5001)e->set(xs::matrixId(0,1),8./17.);
     if(n==6003)e->set(xs::PositionRouteFirst,(destination==43?2:1)/2.);
     if(n==7005)e->set(xs::matrixId(1),.2);
     if(n==8007){if(source==1)e->set(xs::matrixId(1),.1);else e->set(xs::SourceExtensionFirst+1,(source-10)/3.);}
     if(n==9009)e->note(60,false,0,60);
     if(n==11011)e->note(76,true,.7f,76);
     if(n==14013)e->set(xs::Unison,1./3.);
     if(n==17015)e->set(xs::Unison,1);
     if(n==20017)e->allOff();
    }
    xs::DspValidationProbe::full(*b);a->next();b->next();positionEligibleFrames+=xs::DspValidationProbe::positionEligible(*a);double difference=std::max(std::abs(double(a->outputLeft())-b->outputLeft()),std::abs(double(a->outputRight())-b->outputRight()));check(difference==0,"position optimized control changed audio");++samples;
   }
  }
 }
 check(positionEligibleFrames>0,"position optimization was never eligible");
 std::cout<<"PASS full-vs-optimized control: "<<samples<<" stereo frames,4global LFO sources,XMOD/table-position,static/automated parameters; maximum raw/final difference="<<maxDifference<<";position-eligible frames="<<positionEligibleFrames<<'\n';return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
