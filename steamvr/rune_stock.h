#pragma once
// How many stones the rune guide counts for each loose stone it finds (owner
// 2026-12-13: "only runes in cube/inv/stash apply"; never a stone in a socket).
//
// The stash's Gems / Materials / Runes tabs keep one unit per kind of stone,
// with its stack. The SDK's item copy calls each of them quantity 1 (owner's
// 2026-12-14 log: Tal and Tir both one, while his save held four Tal and no
// Tir). So the stack comes from the unit itself: its quantity stat. A slot the
// player emptied keeps its unit at quantity 0, and counts nothing.
//
// The stat is trusted only once it is seen in use: some stone on those tabs reads
// above zero. Before that (no unit list, an older game) the SDK's quantity
// stands, as before, so a failed read never empties the guide.
#include <vector>

namespace framevr::runeguide::stock {
struct Stone {
    bool loose=false;      // on its own cell of inventory, cube or a stash page
    bool advancedTab=false;// on the Gems / Materials / Runes tabs
    int sdkQuantity=1;     // ItemInfo::quantity
    bool unitRead=false;   // the unit was found in the client's item list
    int quantityStat=0;    // its stat 70
};
// True when the tabs' stacks can be read from the units.
inline bool StacksReadable(const std::vector<Stone>& stones) {
    for(const auto& s:stones)
        if(s.advancedTab&&s.unitRead&&s.quantityStat>0)return true;
    return false;
}
// The stones one entry stands for.
inline int Count(const Stone& s,bool stacksReadable) {
    if(!s.loose)return 0;
    if(s.advancedTab&&stacksReadable)return s.unitRead&&s.quantityStat>0?s.quantityStat:0;
    return s.sdkQuantity>1?s.sdkQuantity:1;
}
}
