#pragma once
#include "memory.h"
#include "unit_stats.h"

namespace framevr::runeguide {
// Capture the socket count while the game owns the live unit. Two copies of
// the same base can have different socket counts. Never queue a unit pointer.
inline uint64_t Target(uintptr_t item,uint32_t itemClass) {
    uintptr_t data=0;
    uint32_t quality=0,flags=0;
    if(!ReadMemory(&data,reinterpret_cast<const void*>(item+0x10),sizeof data)||!data||
       !ReadMemory(&quality,reinterpret_cast<const void*>(data),sizeof quality)||quality<1||quality>3||
       !ReadMemory(&flags,reinterpret_cast<const void*>(data+0x18),sizeof flags)||
       !(flags&0x800)||(flags&0x04000000))return itemClass;
    const int sockets=unitstats::GetStat(item,194,0); // item_numsockets
    return sockets>=2&&sockets<=6?itemClass|(uint64_t(sockets)<<32):itemClass;
}
}
