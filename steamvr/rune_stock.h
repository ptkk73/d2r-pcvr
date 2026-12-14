#pragma once
// How many stones the rune guide counts for each loose stone it finds (owner
// 2026-12-13: "only runes in cube/inv/stash apply"; never a stone in a socket).
//
// The stash's Gems / Materials / Runes tabs keep one unit per kind of stone,
// with its stack. The SDK's item copy calls each of them quantity 1 (owner's
// 2026-12-14 log: Tal and Tir both one, while his save held four Tal and no
// Tir), and runes have no quantity stat (stat 70 reads 0 on a full slot). The
// slot's own count byte (vr/gamestate.cpp, SlotCountOffset) is read before it
// comes here; 0 there is a real, emptied slot.
//
// Each tab slot must prove its own quantity. The SDK placeholder is also
// present on empty slots, even if every stack is empty or still loading.
#include <vector>

namespace framevr::runeguide::stock {
struct Stone {
    bool loose=false;      // on its own cell of inventory, cube or a stash page
    bool advancedTab=false;// on the Gems / Materials / Runes tabs
    int sdkQuantity=1;     // ItemInfo::quantity
    bool unitRead=false;   // the unit was found in the client's item list
    int quantityStat=0;    // the slot's count, read live from the game
};
// True when the tabs' stacks can be read from the units.
inline bool StacksReadable(const std::vector<Stone>& stones) {
    for(const auto& s:stones)
        if(s.advancedTab&&s.unitRead&&s.quantityStat>=0)return true;
    return false;
}
// The stones one entry stands for.
inline int Count(const Stone& s,bool stacksReadable) {
    if(!s.loose)return 0;
    if(s.advancedTab)return stacksReadable&&s.unitRead&&s.quantityStat>0?s.quantityStat:0;
    return s.sdkQuantity>1?s.sdkQuantity:1;
}
}
