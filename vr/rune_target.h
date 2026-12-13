#pragma once
#include "memory.h"
#include "unit_stats.h"

namespace framevr::runeguide {
// Capture the socket count while the game owns the live unit. Two copies of
// the same base can have different socket counts. Never queue a unit pointer.
inline uint64_t Target(uintptr_t item,uint32_t itemClass,uint32_t runtimeId=0) {
    uintptr_t data=0;
    uint32_t quality=0,flags=0;
    if(!ReadMemory(&data,reinterpret_cast<const void*>(item+0x10),sizeof data)||!data||
       !ReadMemory(&quality,reinterpret_cast<const void*>(data),sizeof quality)||quality<1||quality>3||
       !ReadMemory(&flags,reinterpret_cast<const void*>(data+0x18),sizeof flags))return itemClass;
    // Bit 30 tags a completed word. Its runtime ID distinguishes copies
    // of the same word on the same base. The beam scanner passes no ID.
    if(flags&0x04000000)
        return runtimeId?(uint64_t(runtimeId)<<32)|0x40000000u|itemClass:itemClass;
    // Hover only: bit 31 marks an unsocketed candidate. Keep the instance ID
    // because otherwise two identical swords at different levels look alike.
    if(!(flags&0x800)){
        if(!runtimeId||itemClass>=0x20000000)return itemClass;
        return (uint64_t(runtimeId)<<32)|0x80000000u|(quality<<29)|itemClass;
    }
    const int sockets=unitstats::GetStat(item,194,0); // item_numsockets
    if(sockets>=(runtimeId?1:2)&&sockets<=6)return itemClass|(uint64_t(sockets)<<32);
    // The native stat reader can be unavailable. Keep the instance for
    // an SDK socket lookup on the UI thread, never the live pointer.
    return runtimeId?(uint64_t(runtimeId)<<32)|0x20000000u|itemClass:itemClass;
}
}
