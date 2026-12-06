// GPL-2.0-or-later. Actual DLL block-size invariance with exact sample events.
#define main production_profile_entry
#include "ProductionHostPerformance.cpp"
#undef main
int main(int argc,char**argv){try{require(argc==2,"DLL path required");Module module(argv[1]);xs::table::Document users;std::vector<float>pcm(128*2);for(int i=0;i<256;++i)pcm[i]=float(.5*std::sin(2*xs::Pi*(i%128)/128)+.1*(i/128)*std::sin(6*xs::Pi*(i%128)/128));users.slots[0]=xs::table::prepareUser(std::move(pcm),128,2,"BLOCK USER");size_t comparisons=0;
 for(int rate:{44100,48000,96000,192000})for(int mode=0;mode<10;++mode){std::vector<float>reference;
  for(int block:{16,32,64,128,256,512,1024}){Runtime runtime(module);auto s=stateFor(mode,8,2);runtime.configure(s,rate,16,8,mode==9?users:xs::table::Document{});std::vector<float>output;output.reserve(2048);
   for(int start=0;start<2048;start+=block){runtime.data.numSamples=std::min(block,2048-start);ParameterChanges changes;EventList events;int32 index=0;
    auto point=[&](int id,int n,double value){changes.addParameterData(xs::hostId(id),index)->addPoint(n,value,index);};
    for(int n=0;n<runtime.data.numSamples;++n){int absolute=start+n;point(xs::oscParam(0,3),n,(absolute%997)/996.);point(xs::oscParam(1,3),n,1-(absolute%997)/996.);
     if(absolute==511){point(xs::oscParam(0,1),n,32/65535.);point(xs::oscParam(0,4),n,1);}
     if(absolute==913)point(xs::oscParam(1,0),n,0);
     if(absolute==1401){point(xs::oscParam(1,0),n,mode==9?1:.5);point(xs::oscParam(1,5),n,1);}
     if(absolute==1700){Event e{};e.type=Event::kNoteOffEvent;e.sampleOffset=n;e.noteOff.pitch=48;e.noteOff.noteId=0;events.addEvent(e);}
    }
    runtime.data.inputEvents=&events;runtime.process(&changes);runtime.data.inputEvents=nullptr;output.insert(output.end(),runtime.left.begin(),runtime.left.begin()+runtime.data.numSamples);
   }
   if(reference.empty())reference=output;else{require(output.size()==reference.size()&&!std::memcmp(output.data(),reference.data(),output.size()*4),"VST3 block-size audio changed");comparisons+=output.size();}
  }
 }
 std::cout<<"PASS actual VST3 block invariance:280 traces across4 rates/10 states/7 blocks; "<<comparisons<<" bit-identical samples; per-sample Position, table/root/reader/Source edits and note-off\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
