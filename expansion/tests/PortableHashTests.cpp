#include "PortableSha256.h"
#include <iostream>
#include <iomanip>
#include <sstream>
#include <string>
int main(){
 const std::string inputs[]={"","abc",std::string(1000000,'a')};
 const char* expected[]={"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"};
 for(int i=0;i<3;++i){xs::portableHash::SHA256 h;h.update(inputs[i].data(),inputs[i].size());std::ostringstream out;for(auto b:h.finish())out<<std::hex<<std::setw(2)<<std::setfill('0')<<unsigned(b);if(out.str()!=expected[i]){std::cerr<<"SHA256 mismatch\n";return 1;}}std::cout<<"SHA256 known-answer tests passed\n";
}
