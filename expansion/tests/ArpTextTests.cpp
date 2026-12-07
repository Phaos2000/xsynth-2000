// GPL-2.0-or-later. ARP percentage formatter/parser roundtrips without VST3 or Windows.
#include "ParamText.h"
#include <iostream>
#include <stdexcept>
using namespace xs;
int main(){try{
  int count=0;
  auto require=[&](bool b,const char*m){++count;if(!b)throw std::runtime_error(m);};
  for(int id:{ArpGate,ArpSwing,ArpChance,ArpAccent}){
    const double scale=id==ArpGate?199.:id==ArpSwing?25.:100.;
    for(int i=0;i<=10000;++i){
      const double v=i/10000.;char label[64]{};extraText(id,v,label,sizeof label);double parsed=-1;
      require(text::parseArpPercentage(id,label,parsed)&&std::abs(parsed-v)<=.5/scale+1.e-12,"displayed ARP percent did not roundtrip");
    }
    double parsed=-1;
    require(text::parseArpPercentage(id,"0.25",parsed)&&parsed==.25,"legacy bare normalized string changed");
    for(const char*bad:{"", "nan%", "inf%", "100Hz", "1.2%foo", "%"})require(!text::parseArpPercentage(id,bad,parsed),"malformed percent accepted");
  }
  double n=-1;
  require(text::parseArpPercentage(ArpGate,"100%",n)&&std::abs(n-.99/1.99)<1.e-12,"Gate 100% is not normalized correctly");
  require(text::parseArpPercentage(ArpChance,"100%",n)&&n==1.,"Chance 100% is not normalized correctly");
  require(text::parseArpPercentage(ArpSwing,"50%",n)&&n==0.,"Swing 50% is not normalized correctly");
  require(text::parseArpPercentage(ArpSwing,"75 %",n)&&n==1.,"Swing 75% is not normalized correctly");
  std::cout<<count<<" ARP percentage checks passed\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
