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
    expect(stepsFor(MorphSource)==13&&stepsFor(MorphYSource)==13,"Legacy MORPH host grid changed");
    expect(stepsFor(MorphSourceExtension)==2&&stepsFor(MorphYSourceExtension)==2,"ARP MORPH source extension grid");
    expect(extraDefault(MorphSource)==1./13&&extraDefault(MorphSourceExtension)==0&&extraDefault(MorphYSourceExtension)==0,"Legacy MORPH defaults changed");
    for(int id:{int(MorphSource),int(MorphYSource)})for(int src=0;src<MorphUiSourceCount;++src){
      auto state=defaults();auto change=[&](int p,double v){state[p]=v;};
      writeMorphSource(change,id,src);
      expect(effectiveMorphSource(state,id)==src,"MORPH source identity drift");
      if(src<MorphHostSourceCount)expect(state[id]==src/13.&&state[morphExtensionId(id)]==0,"Legacy host mapping changed");
      else expect(state[id]==defaults()[id]&&state[morphExtensionId(id)]==(src-13)/2.,"ARP extension changed legacy source");
    }
    struct FakeEngine{std::array<double,Count> state{};void set(int id,double n){state[id]=n;}} e;
    e.state[MorphSnapshots]=1; // VECTOR XY
    e.state[MorphDepth]=1;
    e.state[MorphPosition]=e.state[MorphYPosition]=.5;
    e.state[MorphSourceExtension]=.5;
    e.state[MorphYSourceExtension]=1.;
    morph::Set overlays;overlays.overlays[0].put(21,.9);overlays.overlays[1].put(21,.25);
    morph::Runtime runtime;runtime.install(overlays,e.state.data(),e);
    morph::Inputs input;input.arp[0]=.25;input.arp[1]=-.125;
    runtime.tick(e,input,true);
    expect(runtime.position()==.75&&runtime.positionY()==.375,"ARP X/Y sources did not drive vector morph");
    input.arp[0]=-1;input.arp[1]=1;runtime.tick(e,input,true);
    expect(runtime.position()==0&&runtime.positionY()==1,"ARP sources did not clamp at vector edges");
    runtime.write(MorphSource,1.,e);runtime.write(MorphYSource,0.,e);
    expect(e.state[MorphSourceExtension]==0&&e.state[MorphYSourceExtension]==0,"Legacy MORPH source takeover");
    expect(runtime.wantsEnvelope(),"EG2 must still be old host source /13=1");
    std::cout << checks << " checks, 0 failures\n";
    return 0;
  }catch(const std::exception&e){std::cerr << e.what()<<'\n';return 1;}
}
