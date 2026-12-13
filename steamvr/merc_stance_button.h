#pragma once
#include <algorithm>
#include <atomic>   // companion_ai.h uses std::atomic without including it
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>
#include "companion_ai.h"
#include "leather_menu.h"
#include "respec_button.h"
#include "stats_button.h"

// Merc stance on the tabbed menu's Mercenary page (owner 2026-12-13: "i want a
// settings in merc page", not a VR Settings row). A stamped plaque like Reset
// Skills & Stats (respec_button.h): it names the stance and, under it, what the
// stance does; a laser click moves to the next one and saves it as [gameplay]
// companion_stance. VR only, no game data files. Shown only while Smarter
// mercenary (companion_ai) runs, which the stance builds on.
namespace framevr::mercstancebutton {

// While the tabbed menu shows the Mercenary page and nothing covers it: not its
// Advanced Stats page, a cube, the stash, a merchant or any other world panel.
template<class Names> inline bool Shown(const Names& open) {
    bool menu=false,mercenary=false;
    for(const auto& name:open) {
        const std::string_view n(name);
        if(leather::RoomPanel(n)||n.starts_with("HoradricCube")||n.starts_with("AdvancedStats"))return false;
        menu=menu||n==panels::TabbedMenu;
        mercenary=mercenary||n.starts_with("HirelingInventory")||n.starts_with("MercenaryInventory");
    }
    return menu&&mercenary;
}

// The plaque's two lines per stance (companionai::MercStance order): its name,
// and what picking it means, in metres (a sub-tile is about 0.4 m).
inline constexpr int Stances=companionai::MercStanceCount;
inline constexpr const wchar_t* Titles[Stances]={
    L"Merc stance: Balanced",L"Merc stance: Defensive",L"Merc stance: Aggressive",
    L"Merc stance: Passive",L"Merc stance: Meat shield"};
inline constexpr const wchar_t* Hints[Stances]={
    L"Smarter merc as is, guards you",
    L"Only foes within 4 m of you",
    L"Hunts foes up to 8 m from you",
    L"Never starts fights, stays close",
    L"Never chases, runs back to you"};
static_assert(sizeof Titles/sizeof Titles[0]==companionai::MercStanceCount&&
              sizeof Hints/sizeof Hints[0]==companionai::MercStanceCount,"one plaque per stance");

// A click moves to the next stance, round to Balanced after Meat shield.
constexpr companionai::MercStance Next(companionai::MercStance s) {
    return companionai::MercStance((int(s)+1)%companionai::MercStanceCount);
}

// Where it sits: in the row under the menu art, right of the Advanced Stats
// button (stats_button.h: centred, its top just under the art), inside the
// menu's 16:9 band - the page's own art is never covered. Half again the stats
// button's height for its two lines, four times as wide. Centre as fractions of
// the band from its top left; the Advanced Stats button ends at .5 + .018.
// Not yet checked in a headset (2026-12-13).
constexpr float Height=statsbutton::Size*1.5f,Aspect=4.f,CenterX=.66f,CenterY=.873f+Height*.5f;
constexpr int TexelWidth=384,TexelHeight=96;   // the atlas picture: Aspect to 1
static_assert(TexelWidth==int(Aspect)*TexelHeight,"picture and quad share one aspect");
// The two lines' bands in the picture: the title over the hint.
constexpr int TitleTop=6,TitleHeight=48,HintTop=50,HintHeight=38;
static_assert(HintTop+HintHeight<=TexelHeight,"the hint inside the plaque");
using Spot=respecbutton::Spot;
inline Spot Place(float width,float height) {
    if(!(width>0)||!(height>0))return {};
    const float band=std::min(height,width*9.f/16.f),bandWidth=band*16.f/9.f;
    const float h=Height*band;
    return {(CenterX-.5f)*bandWidth,height*.5f-CenterY*band,h*Aspect,h};
}
inline bool Hit(Spot s,float width,float height,float u,float v){return respecbutton::Hit(s,width,height,u,v);}

// Lays a line's coverage (w x lineHeight) into the picture's coverage (w x h) from row top.
inline void Blit(std::vector<uint8_t>& into,const std::vector<uint8_t>& line,int w,int h,int top,int lineHeight) {
    if(w<=0||into.size()!=size_t(w)*h||line.size()!=size_t(w)*lineHeight)return;
    for(int y=0;y<lineHeight;++y) {
        const int at=top+y;if(at<0||at>=h)continue;
        for(int x=0;x<w;++x) {
            auto& c=into[size_t(at)*w+x];
            c=std::max(c,line[size_t(y)*w+x]);
        }
    }
}
}
