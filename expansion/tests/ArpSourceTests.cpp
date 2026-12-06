// GPL-2.0-or-later. Portable editor matrix source mapping regression.
#include "Core.h"
#include "SourceMenu.h"
#include "Morph.h"
#include <array>
#include <iostream>
#include <stdexcept>
using namespace xs;

int main() {
  try {
    int checks=0;
    auto expect=[&](bool ok,const char* reason) {
      ++checks;
      if(!ok)throw std::runtime_error(reason);
    };
    constexpr int order[]{0,1,11,12,13,2,3,4,5,6,7,8,9,10,14,15};
    static_assert(sizeof order / sizeof *order == SourceCount);
    for(int i=0;i<SourceCount;++i) {
      expect(sourceMenu::identity(i)==order[i],"Wrong displayed source order");
      expect(sourceMenu::position(order[i])==i,"Wrong displayed source position");
    }
    for(int slot=0;slot<MatrixSlots;++slot)for(int from=0;from<SourceCount;++from)for(int to=0;to<SourceCount;++to) {
      std::array<double,Count> s{};s.fill(.25);
      const int base=matrixId(slot),ext=SourceExtensionFirst+slot,arp=ArpSourceFirst+slot;
      auto set=[&](int id,double v) {
        expect(id==base||id==ext||id==arp,"Wrong parameter edit");
        s[id]=v;
      };
      writeSource(set,slot,from);
      auto before=s;
      writeSource(set,slot,to);
      expect(effectiveSource(s,slot)==to,"Source transition did not select expected identity");
      for(int id=0;id<Count;++id)if(id!=base&&id!=ext&&id!=arp)
        expect(s[id]==before[id],"Source transition changed unrelated state");
      if(to<LegacySourceCount)expect(s[base]==to/10.&&s[ext]==0&&s[arp]==0,"Wrong historical source representation");
      else if(to<14)expect(s[base]==before[base]&&s[ext]==(to-10)/3.&&s[arp]==0,"Wrong LFO extension source representation");
      else expect(s[base]==before[base]&&s[ext]==0&&s[arp]==(to-13)/2.,"Wrong arp extension source representation");
      auto selected=s;
      writeSource(set,slot,0);
      expect(effectiveSource(s,slot)==0&&s[base]==0&&s[ext]==0&&s[arp]==0,"Off left source override active");
      for(int id=0;id<Count;++id)if(id!=base&&id!=ext&&id!=arp)
        expect(s[id]==selected[id],"Off changed unrelated state");
    }
    // The host selector and runtime must agree on the ARP-extended MORPH list.
    for(int src=0;src<morph::SourceCount;++src){
      double n=src/double(morph::SourceCount-1);
      expect(morph::sourceIndex(stepped(MorphSource,n))==src,"MORPH X source identity drift");
      expect(morph::sourceIndex(stepped(MorphYSource,n))==src,"MORPH Y source identity drift");
    }
    struct FakeEngine{std::array<double,Count> state{};void set(int id,double n){state[id]=n;}} e;
    e.state[MorphSnapshots]=1; // VECTOR XY
    e.state[MorphDepth]=1;
    e.state[MorphPosition]=e.state[MorphYPosition]=.5;
    e.state[MorphSource]=morph::ArpModA/double(morph::SourceCount-1);
    e.state[MorphYSource]=morph::ArpModB/double(morph::SourceCount-1);
    morph::Set overlays;overlays.overlays[0].put(21,.9);overlays.overlays[1].put(21,.25);
    morph::Runtime runtime;runtime.install(overlays,e.state.data(),e);
    morph::Inputs input;input.arp[0]=.25;input.arp[1]=-.125;
    runtime.tick(e,input,true);
    expect(runtime.position()==.75&&runtime.positionY()==.375,"ARP X/Y sources did not drive vector morph");
    input.arp[0]=-1;input.arp[1]=1;runtime.tick(e,input,true);
    expect(runtime.position()==0&&runtime.positionY()==1,"ARP sources did not clamp at vector edges");
    std::cout << checks << " checks, 0 failures\n";
    return 0;
  }catch(const std::exception&e){std::cerr << e.what()<<'\n';return 1;}
}
