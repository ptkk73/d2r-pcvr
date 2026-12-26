#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

// The corpse beam: a small, faint pillar of light over your own corpse, so the spot where your
// gear lies stands out in a room full of monsters, until you pick the corpse up. In the color of
// the game map's corpse marker, and a third of a loot beam's height (loot_beams.h). VR Settings >
// Interface > Loot beams > Corpse beam ([loot] corpse_beam), On by default. vr/corpse_beam.cpp finds
// the corpse, D2R_Targeting.fxh draws the beam. This header holds the rules.
namespace framevr::corpsebeam {
// The map's own marker (data/hd/global/ui/automap/units.sprite, frame 2): 255, 0, 255.
inline constexpr float Colour[3]={1.f,0.f,1.f};
inline constexpr float HeightM=4.f,CoreM=.12f;   // a loot beam: 12 m tall, 0.18 m
inline constexpr float Strength=.4f;             // of a loot beam's light at 100%
inline constexpr float RangeCells=60;            // as the loot beams
// The server's player units: the unit tables' first, 128 buckets chained through +0x158.
inline constexpr uintptr_t ServerPlayerTable=0x446*8;
inline constexpr uint32_t ModeDying=0,ModeDead=17;

// 0 = unknown. The acts share one range of map coordinates, so a corpse left in another act can
// have a place "near" the hero.
inline constexpr int ActOf(int level) {
    return level<=0?0:level<40?1:level<75?2:level<103?3:level<109?4:5;
}
struct Spot {bool found=false;uint32_t id=0;float x=0,y=0;};   // grid cells

// The hero's own corpse nearest the hero. A corpse is a player unit of its own, lying dead, that
// keeps its owner's name. With no other living player in the game any corpse is the hero's.
// Game thread, local server only; read(address,out,bytes) is a checked read, level(unit) its area.
template<class Read,class Level>
Spot Find(uintptr_t game,uintptr_t self,Read read,Level level) {
    struct Name {char text[16]{};};
    const auto get=[&](uintptr_t a,auto& v){return a>=0x10000&&a<=UINTPTR_MAX-sizeof v&&read(a,&v,sizeof v);};
    const auto place=[&](uintptr_t unit,float& x,float& y){
        uintptr_t path=0;uint16_t p[4]{};
        if(!get(unit+0x38,path)||!get(path,p))return false;
        x=p[1]+p[0]/65536.f;y=p[3]+p[2]/65536.f;return true;
    };
    const auto nameOf=[&](uintptr_t unit,Name& name){
        uintptr_t data=0;return get(unit+0x10,data)&&get(data,name)&&name.text[0]!=0;
    };
    const auto same=[](const Name& a,const Name& b){
        for(size_t i=0;i<sizeof a.text;++i){if(a.text[i]!=b.text[i])return false;if(!a.text[i])break;}
        return true;
    };
    uint32_t own[4]{};float heroX=0,heroY=0;uintptr_t buckets[128]{};
    if(!get(self,own)||own[0]!=0||own[3]==ModeDying||own[3]==ModeDead||!place(self,heroX,heroY)||
       !get(game+ServerPlayerTable,buckets))return {};
    const int act=ActOf(level(self));
    if(!act)return {};
    Name hero;const bool named=nameOf(self,hero);
    Spot mine,any;float mineAt=RangeCells,anyAt=RangeCells;bool others=false;
    unsigned visited=0;
    for(uintptr_t unit:buckets)for(unsigned chain=0;unit&&chain<256&&visited<1024;++chain,++visited) {
        uintptr_t next=0,owner=0;uint32_t h[4]{};
        if(!get(unit+0x158,next)||!get(unit,h))break;
        const uintptr_t at=unit;unit=next;
        if(h[0]!=0||h[2]==own[2]||!get(at+0xd8,owner)||owner!=game)continue;
        if(h[3]!=ModeDead){others=true;continue;}
        Spot spot{true,h[2]};
        if(!place(at,spot.x,spot.y))continue;
        const float d=std::hypot(spot.x-heroX,spot.y-heroY);
        if(!(d<=RangeCells)||ActOf(level(at))!=act)continue;
        if(d<=anyAt){any=spot;anyAt=d;}
        Name name;
        if(named&&d<=mineAt&&nameOf(at,name)&&same(name,hero)){mine=spot;mineAt=d;}
    }
    return mine.found||others?mine:any;
}
}
