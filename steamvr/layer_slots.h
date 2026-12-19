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
enum class Kind : uint8_t {Eye,D,Panel,Hide,Ui,Map,C,B,Bar,Footer,Input,Row,A,None};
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
        case Kind::Panel:return {768,864};
        case Kind::Row:return {512,120};
        case Kind::Bar:return {512,128};
        case Kind::Footer:return {768,96};
        case Kind::Input:return {768,64};
        case Kind::C:return {512,512};
        case Kind::D:return {1280,1024};
        case Kind::Map:return {512,512};
        default:return {};
    }
}
// Drawing order: the kinds' ranks (smaller pictures over bigger ones).
constexpr int Rank(Kind k){return int(k);}
constexpr bool Copied(Kind k){return k==Kind::D||k==Kind::Panel||(k>=Kind::C&&k<=Kind::A);}
// The places after the eyes' (place 0), in order. 1 + 15 = 16, SteamVR's layer limit.
constexpr std::array<Kind,15> Places{Kind::D,Kind::Panel,Kind::Hide,Kind::Ui,Kind::Map,Kind::Map,Kind::C,Kind::C,
                                     Kind::B,Kind::B,Kind::B,Kind::Bar,Kind::Footer,Kind::Input,Kind::Row};
constexpr int PlaceCount=1+int(Places.size());
constexpr Kind PlaceKind(int place){return place<=0?Kind::Eye:place<PlaceCount?Places[size_t(place-1)]:Kind::None;}
// The smallest copy class a w x h picture fits; None if it fits none (it then keeps its own place).
constexpr Kind ClassFor(int w,int h){
    for(Kind k:{Kind::A,Kind::Row,Kind::Bar,Kind::Input,Kind::Footer,Kind::B,Kind::C,Kind::Panel,Kind::D})if(w>0&&h>0&&w<=ClassSize(k).w&&h<=ClassSize(k).h)return k;
    return Kind::None;
}
// Keep the original swapchain and clear texture sizes. The lower half has
// room for a second panel plus a column of wide, short HUD pictures.
constexpr int Gap=2;
constexpr int ImageWidth=2048,ImageHeight=2056;
constexpr Cell CellOf(int place){
    if(place==1)return {0,0,1280,1024};
    if(place==2)return {0,1026,768,864};
    // Native maps and C copies have identical compositor extents.
    if(place==5||place==6)return {1288,(place-5)*(512+Gap),512,512};
    if(place==7||place==8)return {770,1030+(place-7)*(512+Gap),512,512};
    if(place>=9&&place<=11)return {1536,1030+(place-9)*(256+Gap),512,256};
    if(place==12)return {1536,1804,512,128};
    if(place==13)return {0,1892,768,96};
    if(place==14)return {0,1990,768,64};
    if(place==15)return {1536,1934,512,120};
    return {};
}
constexpr bool CanCopy(Kind source,int place,Size actual={}){
    const auto cell=CellOf(place);
    const auto size=actual.w>0&&actual.h>0?actual:ClassSize(source);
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
    auto fits=[&](int i,int p){return CanCopy(kinds[i],p,sizes?sizes[i]:Size{});};
    auto same=[&](int i,int p){
        return previous&&sizes&&sizes[i].w>0&&sizes[i].w==previous[p].w&&sizes[i].h==previous[p].h;
    };
    // Retain distinct native crops across board/caption/menu transitions.
    // The four 512-square slots can all take maps. Use unchanged squares
    // first so returning to the wrist doesn't evict a cached native crop.
    int afterBoard=4;
    for(Kind native:{Kind::Eye,Kind::Hide,Kind::Ui,Kind::Map}){
        for(int i=0;i<required;++i)if(kinds[i]==native){
            int best=-1,score=100;
            for(int p=0;p<fixed;++p){
                if(taken[p])continue;
                const Kind slot=PlaceKind(p);
                if(native==Kind::Ui){
                    if(p<afterBoard||p>8)continue;
                }else if(native==Kind::Map){
                    if(slot!=Kind::Map&&slot!=Kind::C)continue;
                }else if(slot!=native)continue;
                const bool square=previous&&previous[p].w==512&&previous[p].h==512;
                const bool initialUi=p==4&&previous&&previous[p].w==1280&&previous[p].h==1024;
                const int cost=same(i,p)?0:(!previous||!previous[p].w||initialUi||square)?1:2;
                if(cost<score){score=cost;best=p;}
            }
            if(best>=0){put(i,best);if(native==Kind::Ui)afterBoard=best+1;}
        }
    }
    for(int pass=0;pass<2;++pass){
        const int begin=pass?required:0,end=pass?n:required;
        // A narrow crop can fit more cells than its class suggests. Find an
        // augmenting path before changing any extent, e.g. move a compass
        // into a short strip so the taller vitals can use the compass cell.
        auto match=[&](auto&& self,int i,bool allowResize,unsigned& seen)->bool{
            for(int occupied=0;occupied<2;++occupied){
                for(;;){
                    int best=-1,score=1000;
                    for(int p=1;p<fixed;++p){
                        if((seen&(1u<<p))||taken[p]!=bool(occupied)||!fits(i,p))continue;
                        const auto cell=CellOf(p);
                        const bool changed=previous&&previous[p].w&&
                            (previous[p].w!=cell.w||previous[p].h!=cell.h);
                        if(changed&&!allowResize)continue;
                        const int cost=128*changed+(kinds[i]==PlaceKind(p)?0:1+cell.w*cell.h/16384);
                        if(cost<score){score=cost;best=p;}
                    }
                    if(best<0)break;
                    seen|=1u<<best;
                    if(!occupied){put(i,best);return true;}
                    // Never move a native layer, a direct spill, or a required
                    // picture to make room for an optional glow.
                    for(int j=begin;j<end;++j)if(placeOf[j]==best&&fits(j,best)){
                        if(self(self,j,allowResize,seen)){put(i,best);return true;}
                        break;
                    }
                }
            }
            return false;
        };
        for(int resize=0;resize<=(pass?0:1);++resize)
            for(Kind k:{Kind::D,Kind::Panel,Kind::C,Kind::Footer,Kind::Input,Kind::B,Kind::Bar,Kind::Row,Kind::A})
                for(int i=begin;i<end;++i)if(kinds[i]==k&&placeOf[i]<0){
                    unsigned seen=0;
                    match(match,i,resize!=0,seen);
                }
        // Keep peer draw order only where each actual crop fits the other cell.
        for(int i=begin;i<end;++i)if(Copied(kinds[i])&&placeOf[i]>=0)
            for(int j=i+1;j<end;++j)
                if(kinds[i]==kinds[j]&&placeOf[j]>=0&&placeOf[j]<placeOf[i]&&
                   fits(i,placeOf[j])&&fits(j,placeOf[i])){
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
