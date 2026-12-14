#pragma once
#include "sigscan.h"
#include <cstdint>
#include <cstring>
namespace clientunits {
template<class Reader> inline uintptr_t ClientTable(Reader read){
 // FindClientUnit's own RIP-relative table address (3.3.93787 reference).
 // Resolve the displacement rather than assuming an absolute global address.
 const auto fn=d2rsig::Addr(0x9a5d0);uint8_t code[18]{};
 constexpr uint8_t prefix[]={0x4c,0x63,0xca,0x48,0x8d,0x05};
 constexpr uint8_t tail[]={0x8b,0xd1,0x44,0x8b,0xc1,0x49,0x8b,0xc9};
 if(!read(fn,code,sizeof code)||std::memcmp(code,prefix,6)||std::memcmp(code+10,tail,8))return 0;
 int32_t displacement=0;std::memcpy(&displacement,code+6,4);
 return fn+10+intptr_t(displacement);
}
}
