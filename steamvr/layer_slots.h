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
enum class Kind : uint8_t {Eye,D,Panel,Hide,Ui,Map,C,B,A,None};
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
        case Kind::B:return {512,256};
        case Kind::Panel:return {1016,1024};
        case Kind::C:return {512,512};
        case Kind::D:return {1280,1024};
        case Kind::Map:return {512,512};
        default:return {};
    }
}
// Drawing order: the kinds' ranks (smaller pictures over bigger ones).
constexpr int Rank(Kind k){return int(k);}
constexpr bool Copied(Kind k){return k==Kind::A||k==Kind::B||k==Kind::C||k==Kind::D||k==Kind::Panel;}
// The places after the eyes' (place 0), in order. 1 + 15 = 16, SteamVR's layer limit.
constexpr std::array<Kind,15> Places{Kind::D,Kind::Panel,Kind::Hide,Kind::Ui,Kind::Map,Kind::Map,Kind::C,Kind::C,
                                     Kind::B,Kind::B,Kind::B,Kind::A,Kind::A,Kind::A,Kind::A};
constexpr int PlaceCount=1+int(Places.size());
constexpr Kind PlaceKind(int place){return place<=0?Kind::Eye:place<PlaceCount?Places[size_t(place-1)]:Kind::None;}
// The smallest copy class a w x h picture fits; None if it fits none (it then keeps its own place).
constexpr Kind ClassFor(int w,int h){
    for(Kind k:{Kind::A,Kind::B,Kind::C,Kind::Panel,Kind::D})if(w>0&&h>0&&w<=ClassSize(k).w&&h<=ClassSize(k).h)return k;
    return Kind::None;
}
// Keep the original swapchain and clear texture sizes. The lower half has
// room for a second panel plus a column of wide, short HUD pictures.
constexpr int Gap=2;
constexpr int ImageWidth=2048,ImageHeight=2056;
constexpr Cell CellOf(int place){
    if(place==1)return {0,0,1280,1024};
    if(place==2)return {0,1032,1016,1024};
    // Native maps and C copies have identical compositor extents.
    if(place==5||place==6)return {1288,(place-5)*(512+Gap),512,512};
    if(place==7||place==8)return {1018,1030+(place-7)*(512+Gap),512,512};
    if(place>=9&&place<=11)return {1536,1030+(place-9)*(256+Gap),512,256};
    if(place>=12&&place<PlaceCount)return {1808,(place-12)*(128+Gap),128,128};
    return {};
}
constexpr bool CanCopy(Kind source,int place){
    const auto cell=CellOf(place);
    const auto size=ClassSize(source);
    return Copied(source)&&cell.w>=size.w&&cell.h>=size.h;
}
// A picture of w x h centred in its cell: where it goes, and how much bigger its quad is.
struct Fit {int x=0,y=0;float scaleW=1,scaleH=1;};
constexpr Fit Centre(Cell cell,int w,int h){
    return {cell.x+(cell.w-w)/2,cell.y+(cell.h-h)/2,float(cell.w)/float(w),float(cell.h)/float(h)};
}
// Match native layers first, then the most constrained copies. Keep the
// smaller HUD layers above panels and use free map cells before large cells.
inline int Assign(const Kind* kinds,int n,int capacity,int* placeOf,int optionalTail=0,
                  const Size* sizes=nullptr,const Size* previous=nullptr){
    constexpr int Max=32;
    if(capacity>Max)capacity=Max;
    const int fixed=capacity<PlaceCount?capacity:PlaceCount;
    const int required=n-optionalTail;
    std::array<bool,Max> taken{};
    for(int i=0;i<n;++i)placeOf[i]=-1;
    auto put=[&](int i,int p){taken[p]=true;placeOf[i]=p;};
    auto same=[&](int i,int p){
        return previous&&sizes&&sizes[i].w>0&&sizes[i].w==previous[p].w&&sizes[i].h==previous[p].h;
    };
    for(int i=0;i<required;++i){
        const Kind k=kinds[i];
        if(Copied(k)||k==Kind::None)continue;
        if(k==Kind::Map&&previous){
            // Preserve a cached caption extent while another map place is free.
            for(int p=5;p<fixed&&PlaceKind(p)==Kind::Map;++p)
                if(!taken[p]&&(!previous[p].w||same(i,p))){put(i,p);break;}
            if(placeOf[i]>=0)continue;
        }
        for(int p=0;p<fixed;++p)if(!taken[p]&&PlaceKind(p)==k){put(i,p);break;}
    }
    // A second native crop is the class caption. Keep it above the board.
    for(int i=0;i<required;++i)if(kinds[i]==Kind::Ui&&placeOf[i]<0){
        for(int p=5;p<fixed;++p)if(!taken[p]){put(i,p);break;}
    }
    for(int pass=0;pass<2;++pass){
        const int begin=pass?required:0,end=pass?n:required;
        for(Kind k:{Kind::D,Kind::Panel,Kind::C,Kind::B,Kind::A}){
            for(int i=begin;i<end;++i)if(kinds[i]==k){
                int best=-1,score=100;
                for(int p=1;p<fixed;++p){
                    if(taken[p]||!CanCopy(k,p))continue;
                    const auto cell=CellOf(p);
                    // Avoid reclaiming a borrowed place if an equivalent one is steady.
                    const int changed=previous&&previous[p].w&&
                        (previous[p].w!=cell.w||previous[p].h!=cell.h);
                    if(pass&&changed)continue;
                    const int cost=Rank(k)-Rank(PlaceKind(p))+16*changed;
                    if(cost<score){score=cost;best=p;}
                }
                if(best>=0)put(i,best);
            }
        }
        // Borrowing earlier cells must not reverse the painter order of
        // peers (e.g. keyboard over chat). Their cells are interchangeable.
        for(int i=begin;i<end;++i)if(Copied(kinds[i])&&placeOf[i]>=0)
            for(int j=i+1;j<end;++j)
                if(kinds[i]==kinds[j]&&placeOf[j]>=0&&placeOf[j]<placeOf[i]){
                    const int p=placeOf[i];placeOf[i]=placeOf[j];placeOf[j]=p;
                }
        // Never evict a steady place for an optional hit glow. Required
        // overflow prefers the same extent, then a previously unused place.
        for(int i=begin;i<end;++i)if(placeOf[i]<0){
            int best=-1,score=100;
            // Beyond the steady prefix only append contiguously.
            int last=fixed;
            while(last<capacity&&taken[last])++last;
            if(last==capacity)--last;
            for(int p=last;p>=0;--p){
                if(taken[p])continue;
                const int cost=same(i,p)?0:(!previous||!previous[p].w)?1:2;
                if(pass&&(cost!=0||p<5))continue;
                const int priority=cost*4+(p==0?16:p<5?2:0);
                if(priority<score){score=priority;best=p;}
            }
            if(best>=0)put(i,best);
        }
    }
    int left=0;
    for(int i=0;i<required;++i)if(placeOf[i]<0)++left;
    return left;
}
}
