#include "merc_stance_button.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
using namespace framevr;
using companionai::MercStance;

int main() {
    // Shown on the tabbed menu's Mercenary page alone, never under something over it or on the Character page.
    using Names=std::vector<std::string>;
    assert(mercstancebutton::Shown(Names{"UISwitcher","HirelingInventoryPanel"}));
    assert(mercstancebutton::Shown(Names{"UISwitcher","MercenaryInventory"}));
    assert(!mercstancebutton::Shown(Names{"HirelingInventoryPanel"}));                       // no tabbed menu
    assert(!mercstancebutton::Shown(Names{"UISwitcher","CharacterStats"}));                  // the Character page: respec's
    assert(!mercstancebutton::Shown(Names{"UISwitcher","HirelingInventoryPanel","AdvancedStatsPanel"}));
    assert(!mercstancebutton::Shown(Names{"UISwitcher","HirelingInventoryPanel","HoradricCube"}));
    assert(!mercstancebutton::Shown(Names{}));
    assert(!respecbutton::Shown(Names{"UISwitcher","HirelingInventoryPanel"}));            // never both plaques at once

    // A click goes round all five stances and back.
    MercStance s=MercStance::Balanced;
    for(int i=1;i<=companionai::MercStanceCount;++i){s=mercstancebutton::Next(s);assert(int(s)==i%companionai::MercStanceCount);}
    assert(s==MercStance::Balanced);
    assert(mercstancebutton::Next(MercStance::MeatShield)==MercStance::Balanced);
    for(int i=0;i<mercstancebutton::Stances;++i)assert(mercstancebutton::Titles[i][0]&&mercstancebutton::Hints[i][0]);

    // Placed in the row under the art, right of the Advanced Stats button, inside the 16:9 band, never on it.
    const float w=1.6f,h=.9f;
    const auto spot=mercstancebutton::Place(w,h);
    const auto stats=statsbutton::Place(w,h);
    assert(spot.width>0&&spot.height>0&&std::fabs(spot.width-4*spot.height)<1e-5f);
    assert(spot.x-spot.width*.5f>stats.x+stats.size*.5f);                                    // right of the stats button
    assert(spot.x+spot.width*.5f<w*.5f);                                                     // inside the band
    assert(spot.y-spot.height*.5f>-h*.5f&&spot.y+spot.height*.5f<=h*.5f-.873f*h+1e-5f);    // under the art, inside the band
    // The laser: its centre hits, beside it misses, and no spot never hits.
    const float u=.5f+spot.x/w,v=.5f-spot.y/h;
    assert(mercstancebutton::Hit(spot,w,h,u,v));
    assert(!mercstancebutton::Hit(spot,w,h,u,v-spot.height/h));
    assert(!mercstancebutton::Hit(mercstancebutton::Spot{},w,h,u,v));
    assert(mercstancebutton::Place(0,1).width==0);

    // Two lines laid into one picture: each where it belongs, the brighter texel kept.
    constexpr int W=4,H=6;
    std::vector<uint8_t> into(W*H,0),line(W*2,200),low(W*2,50);
    mercstancebutton::Blit(into,line,W,H,1,2);
    mercstancebutton::Blit(into,low,W,H,2,2);
    assert(into[0]==0&&into[W]==200&&into[2*W]==200&&into[3*W]==50&&into[4*W]==0);
    mercstancebutton::Blit(into,line,W,H,5,2);                                                // past the bottom: clipped
    assert(into[5*W]==200);
    std::printf("Merc stance button: shown on the Mercenary page, %d stances round, placed and hit\n",mercstancebutton::Stances);
    return 0;
}
