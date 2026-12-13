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
// Skills & Stats (respec_button.h) names the stance; a laser click on it opens
// a menu over the page that lists every stance with what it does, the game's
// own AI marked as the original (owner: "a menu so sb can see all options and
// pick one for themselves - very descriptive with clear marking which one is
// the original and authentic"). A click on a row picks that stance and saves it
// as [gameplay] companion_stance. VR only, no game data files. Shown while
// Mercenary control (companion_ai) is on.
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
    L"Merc stance: Default (original)",L"Merc stance: Bodyguard",L"Merc stance: Defensive",L"Merc stance: Aggressive",
    L"Merc stance: Passive",L"Merc stance: Meat shield"};
inline constexpr const wchar_t* Hints[Stances]={
    L"Click to see all six stances",L"Click to see all six stances",L"Click to see all six stances",
    L"Click to see all six stances",L"Click to see all six stances",L"Click to see all six stances"};
static_assert(sizeof Titles/sizeof Titles[0]==companionai::MercStanceCount&&
              sizeof Hints/sizeof Hints[0]==companionai::MercStanceCount,"one plaque per stance");

// The next stance, round to Default after Meat shield.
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

// ---- The menu: every stance at once (owner 2026-12-13) ----
// One picture with all six rows, painted once (MenuTexelWidth x MenuTexelHeight): a header, then per row the
// stance's name and two lines on what it does. The row under the laser gets a pale arrow at its left, the
// stance in use a gold diamond at its right (two 64-texel quads), so the open menu takes one large place and two small
// ones (layer_slots.h) - never a quad per row.
inline constexpr const wchar_t* MenuHeader=L"Merc stance  -  pick how your mercenary fights";
inline constexpr const wchar_t* MenuTitles[Stances]={
    L"Default  -  ORIGINAL Diablo II AI (authentic, unchanged)",
    L"Bodyguard  -  the mod's smarter AI",
    L"Defensive  -  guards you",
    L"Aggressive  -  hunts",
    L"Passive  -  escort, never starts a fight",
    L"Meat shield  -  for a weak mercenary"};
inline constexpr const wchar_t* MenuLines[Stances]={
    L"Exactly as Blizzard made it: the mod changes nothing. It picks its own targets, follows and catches up "
    L"to you the game's own way. Your gesture commands still work.",
    L"Spots monsters as far as they spot you, steps in front of monsters coming at you, backs off to you at "
    L"low life and is moved out when stuck. Every stance below builds on this.",
    L"Fights only monsters within 4 m of you (archer, caster: 5.6 m) or on it, and walks back to your side "
    L"past 3 m. The Act 2 mercenary stays within 2 m so its aura covers you.",
    L"Sees twice as far and charges the nearest monster it can see within 8 m of you (Act 2: 5.6 m, its aura "
    L"stays on you). Never steps in front of you.",
    L"Stays within 2.4 m of you (Act 2: 2 m) and hits back only at monsters on it. For running past packs.",
    L"Drops any fight 2.4 m from you, even mid-swing, and comes back. Melee stands 1 m in front of you; the "
    L"Act 1 archer and Act 3 caster 1.2 m behind you, shooting past you."};
static_assert(sizeof MenuTitles/sizeof MenuTitles[0]==Stances&&sizeof MenuLines/sizeof MenuLines[0]==Stances,"a row per stance");
constexpr int MenuTexelWidth=1024,MenuTexelHeight=768,MenuHeaderHeight=72,MenuRowHeight=112,MenuBottom=24;
constexpr int MenuTextLeft=88,MenuTextRight=88,MenuTitleHeight=40,MenuLinesHeight=64,MarkerTexels=64;
static_assert(MenuHeaderHeight+Stances*MenuRowHeight+MenuBottom==MenuTexelHeight,"the rows fill the picture");
static_assert(MenuTitleHeight+MenuLinesHeight<=MenuRowHeight,"a row's text inside its row");
// Where it opens: over the Mercenary page, centred on the menu's 16:9 band, 80% of its height, a hair in
// front of the page (transport.cpp). Its picture's aspect.
constexpr float MenuHeight=.80f,MenuCenterX=.5f,MenuCenterY=.47f;
inline Spot MenuPlace(float width,float height) {
    if(!(width>0)||!(height>0))return {};
    const float band=std::min(height,width*9.f/16.f),bandWidth=band*16.f/9.f;
    const float h=MenuHeight*band;
    return {(MenuCenterX-.5f)*bandWidth,height*.5f-MenuCenterY*band,h*float(MenuTexelWidth)/float(MenuTexelHeight),h};
}
// The row under the laser (u, v on the surface), or -1: off the menu, on its header or its margin.
inline int MenuRow(Spot s,float width,float height,float u,float v) {
    if(!respecbutton::Hit(s,width,height,u,v))return -1;
    const float y=(.5f-v)*height;
    const float texelY=((s.y+s.height*.5f)-y)/s.height*float(MenuTexelHeight);
    const int row=int(std::floor((texelY-float(MenuHeaderHeight))/float(MenuRowHeight)));
    return row>=0&&row<Stances?row:-1;
}
// A row's marker, centred in the row's left margin (the row under the laser) or its right one (the stance
// in use), three quarters of MarkerTexels high in the menu's texels.
inline Spot MarkerPlace(Spot menu,int row,bool right) {
    if(row<0||row>=Stances||!(menu.width>0))return {};
    const float texel=menu.height/float(MenuTexelHeight);
    const float size=float(MarkerTexels)*.75f*texel;
    const float x=right?menu.x+menu.width*.5f-float(MenuTextRight)*.5f*texel:menu.x-menu.width*.5f+float(MenuTextLeft)*.5f*texel;
    return {x,
            menu.y+menu.height*.5f-(float(MenuHeaderHeight)+(float(row)+.5f)*float(MenuRowHeight))*texel,size,size};
}

// The menu's face: dark grained stone with a thin gold rim, faint gold rules between the rows, the
// original's row a touch warmer. Premultiplied RGBA.
inline std::vector<uint8_t> PaintMenu() {
    constexpr int w=MenuTexelWidth,h=MenuTexelHeight;
    std::vector<uint8_t> px(size_t(w)*h*4,0);
    const auto box=[](float x,float y,float hx,float hy,float r) {
        const float qx=std::fabs(x)-hx+r,qy=std::fabs(y)-hy+r;
        return std::hypot(std::max(qx,0.f),std::max(qy,0.f))+std::min(std::max(qx,qy),0.f)-r;
    };
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        const float d=box(x+.5f-w*.5f,y+.5f-h*.5f,w*.5f-1,h*.5f-1,24);
        if(d>0)continue;
        const float a=std::clamp(-d,0.f,1.f);
        const float grain=.6f*statsbutton::StoneNoise(x/18.f,y/18.f)+.4f*statsbutton::StoneNoise(x/5.f+7,y/5.f+3);
        float c[3];
        const float g=.11f+.06f*grain;
        c[0]=g;c[1]=g*.97f;c[2]=g*.92f;
        const int row=(y-MenuHeaderHeight)/MenuRowHeight;
        if(y>=MenuHeaderHeight&&row==0&&y<MenuHeaderHeight+MenuRowHeight){c[0]+=.05f;c[1]+=.035f;c[2]+=.0f;}   // the original
        if(y<MenuHeaderHeight){for(auto& v:c)v*=.75f;}
        const bool rule=y>=MenuHeaderHeight&&(y-MenuHeaderHeight)%MenuRowHeight==0&&x>24&&x<w-24&&row<=Stances;
        if(rule){c[0]=.42f;c[1]=.33f;c[2]=.16f;}
        if(d>-5){c[0]=.80f;c[1]=.64f;c[2]=.33f;}   // the rim
        auto* p=&px[(size_t(y)*w+x)*4];
        for(int i=0;i<3;++i)p[i]=uint8_t(std::clamp(c[i]*a,0.f,1.f)*255.f+.5f);
        p[3]=uint8_t(a*255.f+.5f);
    }
    return px;
}
// The markers: the stance in use a gold diamond, the row under the laser a pale arrow. Premultiplied RGBA.
inline std::vector<uint8_t> PaintMarker(bool current) {
    constexpr int n=MarkerTexels;
    std::vector<uint8_t> px(size_t(n)*n*4,0);
    constexpr int S=4;
    for(int y=0;y<n;++y)for(int x=0;x<n;++x) {
        float cover=0;
        for(int sy=0;sy<S;++sy)for(int sx=0;sx<S;++sx) {
            const float fx=(x+(sx+.5f)/S)/n-.5f,fy=(y+(sy+.5f)/S)/n-.5f;
            const bool in=current?std::fabs(fx)+std::fabs(fy)<=.40f
                                 :(fx>=-.30f&&fx<=.34f&&std::fabs(fy)<=.34f*(.34f-fx)/.64f);
            cover+=in?1.f:0.f;
        }
        cover/=float(S*S);
        const float c[3]={current?.95f:.92f,current?.76f:.92f,current?.36f:.88f};
        auto* p=&px[(size_t(y)*n+x)*4];
        for(int i=0;i<3;++i)p[i]=uint8_t(c[i]*cover*255.f+.5f);
        p[3]=uint8_t(cover*255.f+.5f);
    }
    return px;
}
// Lays text coverage over a premultiplied face in one colour (0-1 RGB): the menu's gold names, white lines.
inline void StampColor(std::vector<uint8_t>& face,const std::vector<uint8_t>& coverage,int w,int h,const float rgb[3]) {
    if(w<=0||h<=0||face.size()!=size_t(w)*h*4||coverage.size()!=size_t(w)*h)return;
    for(size_t i=0;i<coverage.size();++i) {
        const float a=coverage[i]/255.f;if(a<=0)continue;
        auto* p=&face[i*4];const float under=p[3]/255.f;
        if(under<=0)continue;
        for(int k=0;k<3;++k)p[k]=uint8_t(std::clamp(p[k]*(1-a)+rgb[k]*255.f*a*under,0.f,255.f)+.5f);
    }
}
// Lays a block's coverage (bw x bh) into a picture's coverage (w x h) at (left, top).
inline void BlitAt(std::vector<uint8_t>& into,const std::vector<uint8_t>& block,int w,int h,int left,int top,int bw,int bh) {
    if(into.size()!=size_t(w)*h||block.size()!=size_t(bw)*bh)return;
    for(int y=0;y<bh;++y)for(int x=0;x<bw;++x) {
        const int tx=left+x,ty=top+y;
        if(tx<0||ty<0||tx>=w||ty>=h)continue;
        auto& c=into[size_t(ty)*w+tx];c=std::max(c,block[size_t(y)*bw+x]);
    }
}
}
