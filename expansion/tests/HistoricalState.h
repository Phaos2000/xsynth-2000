// Independent byte writer for historical flat-state test fixtures. Not production code.
#pragma once
#include "Core.h"
inline std::vector<uint8_t> historicalState(const xs::State&s,int count=xs::PreWavetableCount,int version=6){
 std::vector<uint8_t>b={'X','S','E','D',uint8_t(version),0,0,0};
 for(int i=0;i<count;++i){uint64_t bits;std::memcpy(&bits,&s[i],8);for(int j=0;j<8;++j)b.push_back(uint8_t(bits>>(j*8)));}return b;
}
