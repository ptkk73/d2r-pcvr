#include "merc_stance_button.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <string_view>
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
    MercStance s=MercStance::Default;
    for(int i=1;i<=companionai::MercStanceCount;++i){s=mercstancebutton::Next(s);assert(int(s)==i%companionai::MercStanceCount);}
    assert(s==MercStance::Default);
    assert(mercstancebutton::Next(MercStance::MeatShield)==MercStance::Default);
    assert(mercstancebutton::Next(MercStance::Default)==MercStance::Bodyguard);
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
    // The menu: every stance a row, the original first; inside the band, over the page, above the stats row.
    namespace mb=mercstancebutton;
    assert(std::wstring_view(mb::MenuTitles[0]).find(L"ORIGINAL")!=std::wstring_view::npos);
    for(int i=0;i<mb::Stances;++i)assert(mb::MenuTitles[i][0]&&std::wstring_view(mb::MenuLines[i]).size()>40);
    const auto menu=mb::MenuPlace(w,h);
    assert(std::fabs(menu.width/menu.height-4.f/3.f)<1e-4f);
    assert(menu.y-menu.height*.5f>h*.5f-.873f*h-1e-4f);                                     // above the stats row
    assert(menu.y+menu.height*.5f<=h*.5f+1e-5f&&std::fabs(menu.x)<1e-5f);
    // Each row's middle hits that row; the header and off the menu hit none.
    for(int row=0;row<mb::Stances;++row) {
        const auto m=mb::MarkerPlace(menu,row,false);
        const float rv=.5f-m.y/h;
        assert(mb::MenuRow(menu,w,h,.5f,rv)==row);
        const auto r=mb::MarkerPlace(menu,row,true);
        assert(std::fabs(r.y-m.y)<1e-6f&&r.x>m.x&&r.width>0);
    }
    const float headerV=.5f-(menu.y+menu.height*.5f-menu.height*20.f/mb::MenuTexelHeight)/h;
    assert(mb::MenuRow(menu,w,h,.5f,headerV)==-1);
    assert(mb::MenuRow(menu,w,h,.01f,.5f)==-1&&mb::MenuRow(mb::Spot{},w,h,.5f,.5f)==-1);
    assert(mb::MarkerPlace(menu,-1,false).width==0&&mb::MarkerPlace(menu,mb::Stances,true).width==0);
    // Its pictures at the sizes the atlas holds; the face opaque inside, clear at its corner.
    const auto face=mb::PaintMenu();
    assert(face.size()==size_t(mb::MenuTexelWidth)*mb::MenuTexelHeight*4);
    assert(face[3]==0&&face[(size_t(mb::MenuTexelHeight/2)*mb::MenuTexelWidth+mb::MenuTexelWidth/2)*4+3]==255);
    const auto diamond=mb::PaintMarker(true),arrow=mb::PaintMarker(false);
    assert(diamond.size()==size_t(mb::MarkerTexels)*mb::MarkerTexels*4&&arrow.size()==diamond.size());
    assert(diamond[(size_t(32)*64+32)*4+3]==255&&diamond[3]==0&&arrow[3]==0);
    std::vector<uint8_t> px(4*4*4,255),cov(16,0);cov[5]=255;
    const float red[3]={1,0,0};mb::StampColor(px,cov,4,4,red);
    assert(px[5*4]==255&&px[5*4+1]==0&&px[0+1]==255);
    std::vector<uint8_t> big(6*6,0),block(2*2,9);mb::BlitAt(big,block,6,6,5,5,2,2);
    assert(big[5*6+5]==9&&big[0]==0);
    std::printf("Merc stance button: shown on the Mercenary page, %d stances, plaque and menu placed and hit\n",mercstancebutton::Stances);
    return 0;
}
