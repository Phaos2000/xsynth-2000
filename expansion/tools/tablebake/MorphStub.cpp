#include "Core.h"
#include "Morph.h"
#include <memory>
namespace xs::morph{
std::vector<uint8_t> encodePayload(const Set&s){return s.empty()?std::vector<uint8_t>{}:encode(s);}
bool decodePayload(const uint8_t*p,size_t n,uint16_t version,std::shared_ptr<const Set>&out){Set s;if(!decode(p,n,version,s)){out.reset();return false;}out=s.empty()?nullptr:std::make_shared<const Set>(s);return true;}
}
