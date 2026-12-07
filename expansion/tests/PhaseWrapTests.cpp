// GPL-2.0-or-later. Bitwise differential tests of the actual isolated helper.
#include "PhaseWrap.h"
#include <array>
#include <cfenv>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
float original(float v){return v>0&&v<1?v:v-std::floor(v);}
template<int N> void check(const std::array<float,4>&input,uint64_t&count){
 alignas(16)float expected[4],actual[4],position[4];bool ew[4]{},aw[4]{};
 std::memcpy(expected,input.data(),16);std::memcpy(actual,input.data(),16);std::memcpy(position,input.data(),16);
 for(int i=0;i<N;++i){ew[i]=expected[i]>=1||expected[i]<0;expected[i]=original(expected[i]);}
 xs::phaseWrap::advance<N>(actual,aw);xs::phaseWrap::position<N>(position);
 if(std::memcmp(expected,actual,N*4)||std::memcmp(expected,position,N*4)||std::memcmp(ew,aw,N*sizeof(bool)))throw std::runtime_error("wrap differential mismatch");count+=N*2;
}
float fromBits(uint32_t bits){float value;std::memcpy(&value,&bits,sizeof value);return value;}

void checkScalar(float unwrapped,float modulation,uint64_t&count){
 const bool expectedWrap=unwrapped>=1.f||unwrapped<0.f;
 const float expectedStored=original(unwrapped);
 const float expectedRead=original(expectedStored+modulation);
 bool actualWrap=false;float actualStored=0;
 const float actualRead=xs::phaseWrap::advanceScalar(unwrapped,modulation,actualStored,actualWrap);
 if(actualWrap!=expectedWrap||std::memcmp(&actualStored,&expectedStored,sizeof(float))
    ||std::memcmp(&actualRead,&expectedRead,sizeof(float)))throw std::runtime_error("scalar wrap/read phase mismatch");
 ++count;
}

uint64_t scalarCases(){
 const auto savedCsr=_mm_getcsr();
 const int savedRound=std::fegetround();
 uint64_t count=0;
 constexpr uint32_t edges[]={0u,0x80000000u,1u,0x80000001u,0x007fffffu,0x00800000u,
   0x3f7fffffu,0x3f800000u,0x3f800001u,0x3fffffffu,0x40000000u,0x40000001u,
   0xbf800000u,0x7f7fffffu,0xff7fffffu,0x7f800000u,0xff800000u,0x7fc12345u};
 for(int round:{FE_TONEAREST,FE_UPWARD,FE_DOWNWARD,FE_TOWARDZERO}){
   if(std::fesetround(round))throw std::runtime_error("rounding mode unavailable");
   for(unsigned flags:{0u,0x40u,0x8000u,0x8040u}){
     _mm_setcsr((_mm_getcsr()&~0x8040u)|flags);
     for(auto phase:edges)for(auto pm:edges){
       if((phase&0x7f800000u)==0x7f800000u&&(pm&0x7f800000u)==0x7f800000u)continue;
       checkScalar(fromBits(phase),fromBits(pm),count);
     }
     uint32_t seed=0x2000cafeu;
     auto random=[&](){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
     for(int i=0;i<12000;++i){
       const unsigned exponent=i%3==0?0x3f000000u:i%3==1?0x3f800000u:0xbf800000u;
       const float phase=fromBits(exponent|(random()&0x007fffffu));
       const float pm=(i&2)?fromBits((random()&0x807fffffu)|0x3f000000u):fromBits((i&1)?0u:0x80000000u);
       checkScalar(phase,pm,count);
     }
   }
 }
 std::fesetround(savedRound);
 _mm_setcsr(savedCsr);
 return count;
}

int main(){try{const auto scalarCount=scalarCases();uint64_t count=0;uint32_t seed=0x2000abcd;auto random=[&]{seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
 for(unsigned csr:{0u,0x8040u}){unsigned old=_mm_getcsr();_mm_setcsr((old&~0x8040)|csr);
  constexpr uint32_t edges[]={0,0x80000000,0x3f800000,0x3f7fffff,0x3f800001,0xbf800000,1,0x80000001,0x7f800000,0xff800000,0x7fc12345,0x7f812345,0x7f7fffff,0xff7fffff};
  for(uint32_t a:edges)for(uint32_t b:edges){std::array<uint32_t,4> bits{a,b,0x3f000000,0x7f812345};std::array<float,4>x;std::memcpy(x.data(),bits.data(),16);check<3>(x,count);check<4>(x,count);}
  for(int i=0;i<2000000;++i){std::array<uint32_t,4>bits{random(),random(),random(),random()};if(i&1)for(auto&b:bits)b=(b&0x007fffff)|0x3f000000;std::array<float,4>x;std::memcpy(x.data(),bits.data(),16);check<3>(x,count);check<4>(x,count);}
  _mm_setcsr(old);
 }
 std::cout<<"PASS scalar stored/read phases and wrap flags; cases="<<scalarCount<<"; four rounding modes, independent FTZ/DAZ policies\n";
 std::cout<<"PASS exact wrapped flags and float bits; values="<<count<<"; FTZ/DAZ both policies; N3/N4, signed zero, boundaries, extreme/NaN inputs\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
