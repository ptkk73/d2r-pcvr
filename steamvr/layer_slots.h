#pragma once
#include <array>
#include <cstdint>

// Steady layer slots (owner 2026-12-03: the Steam Frame flash on SteamVR 2.19.6 "happens just
// looking around too ... we need to fix this. Rolling back to previous version is not an option").
// SteamVR keeps its own copy of each layer, one per place in the frame's list, sized to the layer's
// image rectangle, and remakes it when the picture at a place changes size (xrclient: "Created shared
// texture 'Scene resize ...'"). On SteamVR 2.19 every such remake flashes across the view on the Steam
// Frame. With only the eye images submitted (a dev build, 2026-12-03 00:40) SteamVR made no copy at all
// in the world and nothing flashed.
// So the frame keeps a fixed list of places with stable sizes whenever possible: place 0 the eyes, then two large cells,
// native menus, then size classes biggest first. A picture from the static or shared atlas is copied,
// centred, into a cell of its class in the slot image (one swapchain), and its quad grows by the margin
// so it shows at the same size and place; a place nothing uses holds a stand-in of its own size, a
// millimetre behind the head. Smaller pictures stay over bigger ones, as before, and the native menus over
// the largest (the leather hide is one: it goes under the tabbed menu; owner 2026-12-03, the hide covered
// the inventory when the menus' place came first).
// Value-only: nothing here touches D3D12 or OpenXR.
namespace framevr::layerslots {
// Drawing order: each over the ones before it. Hide: the leather hide under the tabbed menu, at its own place straight
// from the static atlas at its own size - copied into a cell and grown by the margin it fought with the menu a hair
// in front of it (owner 2026-12-03: gone with the steady places off, back with them on).
enum class Kind : uint8_t {Eye,D,Hide,Ui,Map,C,B,A,None};
struct Size {int w=0,h=0;};
struct Cell {int x=0,y=0,w=0,h=0;};
// A known, unchanged atlas picture can stay in an acquired swapchain image.
// Track each image separately; zero revision means dynamic/unknown and must copy.
struct CopyStamp {
    uintptr_t source=0;
    uint64_t revision=0;
    int sx=0,sy=0,w=0,h=0,dx=0,dy=0;
    bool Same(const CopyStamp& b) const {
        return revision&&revision==b.revision&&source==b.source&&sx==b.sx&&sy==b.sy&&
            w==b.w&&h==b.h&&dx==b.dx&&dy==b.dy;
    }
};
// The copy classes' cell sizes (D: VR Settings' canvas, the largest picture), and the map's place.
constexpr Size ClassSize(Kind k){
    switch(k){
        case Kind::A:return {128,128};
        case Kind::B:return {256,256};
        case Kind::C:return {512,512};
        case Kind::D:return {1280,1024};
        case Kind::Map:return {512,512};
        default:return {};
    }
}
// Drawing order: the kinds' ranks (smaller pictures over bigger ones).
constexpr int Rank(Kind k){return int(k);}
constexpr bool Copied(Kind k){return k==Kind::A||k==Kind::B||k==Kind::C||k==Kind::D;}
// The places after the eyes' (place 0), in order. 1 + 15 = 16, SteamVR's layer limit.
constexpr std::array<Kind,15> Places{Kind::D,Kind::D,Kind::Hide,Kind::Ui,Kind::Map,Kind::Map,Kind::C,Kind::C,
                                     Kind::B,Kind::B,Kind::B,Kind::A,Kind::A,Kind::A,Kind::A};
constexpr int PlaceCount=1+int(Places.size());
constexpr Kind PlaceKind(int place){return place<=0?Kind::Eye:place<PlaceCount?Places[size_t(place-1)]:Kind::None;}
// The smallest copy class a w x h picture fits; None if it fits none (it then keeps its own place).
constexpr Kind ClassFor(int w,int h){
    for(Kind k:{Kind::A,Kind::B,Kind::C,Kind::D})if(w>0&&h>0&&w<=ClassSize(k).w&&h<=ClassSize(k).h)return k;
    return Kind::None;
}
// The slot image: the copy places' cells, Gap apart. D's two down the left, C, B and A to their right.
constexpr int Gap=8;
constexpr int ImageWidth=1280+Gap+512+Gap+256;
constexpr int UiTop=4*(512+Gap);
constexpr int HideTop=UiTop+1152+Gap;
constexpr int ImageHeight=HideTop+800;
constexpr int MaxPlaces=32;
constexpr Cell CellOf(int place){
    constexpr int right=1280+Gap,small=right+512+Gap;
    if(place==0)return {1032+200,HideTop+600,192,192}; // only for a completely full frame without eyes
    if(place==3)return {0,HideTop,1024,800};
    if(place==4)return {0,UiTop,2048,1152};
    if(place>=PlaceCount&&place<MaxPlaces){
        const int i=place-PlaceCount;
        return {1032+(i%5)*200,HideTop+(i/5)*200,192,192};
    }
    if(place==1||place==2)return {0,(place-1)*(1024+Gap),1280,1024};
    // Native maps and copied C pictures have identical compositor extents.
    if(place>=5&&place<=8)return {right,(place-5)*(512+Gap),512,512};
    if(place>=9&&place<=11)return {small,(place-9)*(256+Gap),256,256};
    if(place>=12&&place<PlaceCount)return {small,3*(256+Gap)+(place-12)*(128+Gap),128,128};
    return {};
}
// A picture of w x h centred in its cell: where it goes, and how much bigger its quad is.
struct Fit {int x=0,y=0;float scaleW=1,scaleH=1;};
constexpr Fit Centre(Cell cell,int w,int h){
    return {cell.x+(cell.w-w)/2,cell.y+(cell.h-h)/2,float(cell.w)/float(w),float(cell.h)/float(h)};
}
// Reserve native places first. Fit required copies largest first, then optional
// glows. Only copy into compatible cells. Surplus pictures are resampled into
// unused cells without changing the compositor extent.
inline int Assign(const Kind* kinds,int n,int capacity,int* placeOf,int optionalTail=0){
    constexpr int Max=MaxPlaces;
    if(capacity>Max)capacity=Max;
    const int fixed=capacity<PlaceCount?capacity:PlaceCount;
    const int required=n-optionalTail;
    std::array<bool,Max> taken{};
    for(int i=0;i<n;++i)placeOf[i]=-1;
    auto take=[&](int i,int first,int end,Kind want=Kind::None){
        for(int p=first;p<end;++p)if(!taken[p]&&(want==Kind::None||PlaceKind(p)==want)){
            taken[p]=true;placeOf[i]=p;return true;
        }
        return false;
    };
    for(int i=0;i<required;++i)
        if(!Copied(kinds[i])&&kinds[i]!=Kind::None)take(i,0,fixed,kinds[i]);
    // Keep secondary menu crops above their board and below pointers.
    for(int i=0;i<required;++i)
        if(kinds[i]==Kind::Ui&&placeOf[i]<0)take(i,5,fixed);
    for(int pass=0;pass<2;++pass){
        const int begin=pass?required:0,end=pass?n:required;
        for(Kind k:{Kind::D,Kind::C,Kind::B,Kind::A})
            for(int i=begin;i<end;++i)if(kinds[i]==k){
                for(Kind dest:{Kind::A,Kind::B,Kind::C,Kind::Map,Kind::D})
                    if(ClassSize(dest).w>=ClassSize(k).w&&take(i,1,fixed,dest))break;
            }
        for(int i=begin;i<end;++i)if(placeOf[i]<0){
            // Use spare overlay positions before borrowing native places.
            if(take(i,5,fixed)||take(i,PlaceCount,capacity))continue;
            if(!pass&&!take(i,1,fixed))take(i,0,fixed);
        }
    }
    int left=0;
    for(int i=0;i<required;++i)if(placeOf[i]<0)++left;
    return left;
}
constexpr bool CanCopy(Kind source,int place){
    const auto cell=CellOf(place);
    const auto size=ClassSize(source);
    return Copied(source)&&cell.w>=size.w&&cell.h>=size.h;
}
}
