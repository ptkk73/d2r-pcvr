#include "layer_slots.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace framevr::layerslots;

int main() {
    // Sixteen places, SteamVR's limit: the eyes, the largest class, the native menus over it (the hide under
    // the tabbed menu), then the other classes biggest first.
    static_assert(PlaceCount==16&&ImageWidth==2048&&ImageHeight==2056);
    assert(PlaceKind(0)==Kind::Eye&&PlaceKind(1)==Kind::D&&PlaceKind(3)==Kind::Hide&&PlaceKind(4)==Kind::Ui&&PlaceKind(15)==Kind::Row&&PlaceKind(16)==Kind::None);
    {
        // The frame's order with the inventory on the hide: the eyes, the hide (914 x 700), the menu, the laser's dot.
        const Kind kinds[]={Kind::Eye,Kind::Hide,Kind::Ui,ClassFor(64,64)};
        assert(!Copied(Kind::Hide)&&CellOf(3).w==0);   // its own place, never a copy
        int place[4];
        assert(Assign(kinds,4,16,place)==0&&place[0]<place[1]&&place[1]<place[2]&&place[2]<place[3]);
    }
    for(int p=1;p+1<PlaceCount;++p)assert(Rank(PlaceKind(p))<=Rank(PlaceKind(p+1)));   // smaller pictures drawn later
    // Every copy place has a cell of its class's size inside the image, each a gap from the others.
    for(int p=0;p<PlaceCount;++p) {
        const Cell c=CellOf(p);
        if(!Copied(PlaceKind(p))&&PlaceKind(p)!=Kind::Map){assert(c.w==0&&c.h==0);continue;}
        assert(c.w==ClassSize(PlaceKind(p)).w&&c.h==ClassSize(PlaceKind(p)).h);
        assert(c.x>=0&&c.y>=0&&c.x+c.w<=ImageWidth&&c.y+c.h<=ImageHeight);
        for(int q=p+1;q<PlaceCount;++q) {
            if(!CellOf(q).w)continue;
            const Cell d=CellOf(q);
            assert(c.x+c.w+Gap<=d.x||d.x+d.w+Gap<=c.x||c.y+c.h+Gap<=d.y||d.y+d.h+Gap<=c.y);
        }
    }
    // The frame's pictures by their sizes (panel_atlas.h and the painters'): each in the smallest class.
    assert(ClassFor(64,64)==Kind::A&&ClassFor(64,32)==Kind::A&&ClassFor(128,81)==Kind::A&&ClassFor(96,96)==Kind::A&&ClassFor(32,16)==Kind::A);
    assert(ClassFor(128,256)==Kind::B&&ClassFor(240,144)==Kind::B&&ClassFor(256,192)==Kind::B&&ClassFor(64,160)==Kind::B);
    assert(ClassFor(320,64)==Kind::Row&&ClassFor(512,96)==Kind::Row&&ClassFor(512,256)==Kind::B&&ClassFor(512,112)==Kind::Row&&ClassFor(512,512)==Kind::C);
    assert(ClassFor(640,320)==Kind::Panel&&ClassFor(768,768)==Kind::Panel&&ClassFor(914,700)==Kind::D&&ClassFor(768,864)==Kind::Panel&&ClassFor(1280,1024)==Kind::D);
    assert(ClassFor(1536,112)==Kind::None&&ClassFor(0,10)==Kind::None);
    // Centred: the picture's offset in its cell, and the quad's growth.
    {
        const Fit f=Centre(CellOf(12),128,81);
        assert(f.x==CellOf(12).x+192&&f.y==CellOf(12).y+23&&std::fabs(f.scaleW-1)<1e-6f&&std::fabs(f.scaleH-128.f/81.f)<1e-6f);
        const Fit g=Centre(CellOf(1),768,768);
        assert(g.x==256&&g.y==128&&std::fabs(g.scaleW-1280.f/768.f)<1e-6f&&std::fabs(g.scaleH-1024.f/768.f)<1e-6f);
    }
    // Placing: bigger first, each kind in its own places in order; the eyes at 0.
    {
        const Kind kinds[]={Kind::Eye,Kind::A,Kind::D,Kind::B,Kind::A,Kind::Ui,Kind::Map};
        int place[7];
        assert(Assign(kinds,7,16,place)==0);
        assert(place[0]==0&&place[2]==1&&place[5]==4&&place[6]==5&&place[3]==9&&place[1]==10&&place[4]==12);
    }
    // Maps keep priority. Spare map cells accept copies of the same size.
    {
        const Kind kinds[]={Kind::C,Kind::C,Kind::C,Kind::Map,Kind::Ui,Kind::A};
        int place[6];
        assert(!Assign(kinds,6,16,place));
        assert(place[3]==5&&place[0]==6&&place[1]==7&&place[2]==8&&CanCopy(Kind::C,6));
        const Kind caption[]={Kind::Eye,Kind::Ui,Kind::Ui,Kind::A};
        assert(!Assign(caption,4,16,place));
        assert(place[1]<place[2]&&place[2]<place[3]&&!CanCopy(Kind::Ui,place[2]));
    }
    {
        const Kind kinds[]={Kind::Eye,Kind::D,Kind::Panel,Kind::D,Kind::None,Kind::A};
        int place[6];
        assert(!Assign(kinds,6,16,place,1));
        assert(place[1]==1&&place[2]==2&&!CanCopy(Kind::D,place[3]));
        assert(place[4]>=0&&!CanCopy(Kind::None,place[4]));
        assert(!Assign(kinds,6,5,place,1)&&place[5]==-1);
        assert(Assign(kinds,6,5,place)==1);
    }
    // Use real source sizes, including small markers that can fit a thin strip.
    const auto fixed=[](const Size* sizes,int n){
        Kind kinds[16]{};int place[16];bool used[16]{};
        for(int i=1;i<n;++i)kinds[i]=sizes[i].w?ClassFor(sizes[i].w,sizes[i].h):Kind::Map;
        assert(!Assign(kinds,n,16,place,0,sizes));
        for(int i=0;i<n;++i){
            assert(place[i]>=0&&place[i]<16&&!used[place[i]]);
            used[place[i]]=true;
            if(Copied(kinds[i]))assert(CanCopy(kinds[i],place[i],sizes[i]));
        }
    };
    {
        // Both maps, low HP and mana, guard strain, six companion rows,
        // wrist vitals, compass and marker, location and both merc bars.
        const Size combat[]={{},{},{},{1024,1024},{512,512},{256,256},{768,864},
                             {512,256},{512,96},{32,16},{256,80},{512,80},{512,80}};
        fixed(combat,13);
        const Size chat[]={{},{768,88},{768,512},{768,62},{640,320},{64,32},{64,64},{64,64}};
        fixed(chat,8);
        const Size belt[]={{},{128,81},{128,81},{128,81},{128,81},{96,96},{96,96},{512,80}};
        fixed(belt,8);
        const Size party[]={{},{512,80},{512,80},{512,80},{512,80},
                            {512,80},{512,80},{512,80},{512,80}};
        fixed(party,9);
        const Size full[]={{},{},{},{1024,1024},{768,768},{512,512},{512,512},
                           {512,256},{256,192},{128,256},{128,81},{128,81},{128,81},{64,32}};
        fixed(full,14);
    }
    {
        // A returning board and caption must keep their sizes. Two maps
        // still have steady places while the two native crops are idle.
        Size previous[16]{},sizes[4]{};
        previous[4]={1536,1536};previous[5]=sizes[1]={1536,190};
        previous[6]=sizes[2]={768,285};previous[7]=previous[8]={512,512};
        const Kind ui[]={Kind::Eye,Kind::Ui,Kind::Ui,Kind::A};
        int place[4];assert(!Assign(ui,4,16,place,0,sizes,previous));
        assert(place[1]==5&&place[2]==6&&place[3]>6);
        const Kind maps[]={Kind::Eye,Kind::Map,Kind::Map};
        sizes[1]=sizes[2]={512,512};
        assert(!Assign(maps,3,16,place,0,sizes,previous)&&place[1]==7&&place[2]==8);
    }
    {
        const Kind kinds[]={Kind::Eye,Kind::D,Kind::Panel,Kind::Panel};
        Size previous[16]{},sizes[4]{};
        previous[13]=sizes[3]={768,512};
        int place[4];
        assert(!Assign(kinds,4,16,place,0,sizes,previous)&&place[3]==13);
    }
    // Even an extreme class imbalance preserves all required layers up to capacity.
    for(int capacity:{8,16,24,32}){
        Kind kinds[32]{};int place[32];bool used[32]{};
        for(int i=1;i<capacity;++i)kinds[i]=Kind::C;
        assert(!Assign(kinds,capacity,capacity,place));
        for(int i=0;i<capacity;++i){
            assert(place[i]>=0&&place[i]<capacity&&!used[place[i]]);
            used[place[i]]=true;
        }
    }
    // Three acquired images each receive blood once; a dried visor adds no
    // copies. Drips/fades update all three, and other content invalidates it.
    {
        std::array<CopyStamp,3> images{};
        CopyStamp blood{123,1,0,500,768,768,256,128};
        int copies=0;
        auto draw=[&](int image,CopyStamp picture,bool success=true){
            if(!images[image].Same(picture)) {
                ++copies;
                images[image]=success?picture:CopyStamp{};
            }
        };
        for(int frame=0;frame<90;++frame)draw(frame%3,blood);
        assert(copies==3);
        ++blood.revision;
        for(int frame=0;frame<90;++frame)draw(frame%3,blood);
        assert(copies==6);
        auto other=blood;other.revision=0;
        draw(0,other);draw(0,blood);assert(copies==8);
        ++blood.revision;draw(0,blood,false);draw(0,blood);assert(copies==10);
        auto moved=blood;++moved.dx;assert(!blood.Same(moved));
        auto recreated=blood;++recreated.source;assert(!blood.Same(recreated));
        auto crop=blood;++crop.sx;assert(!blood.Same(crop));
        assert(!CopyStamp{}.Same(CopyStamp{}));
        images={};draw(0,blood);assert(copies==11);
    }
    std::puts("layer slots: ok");
    return 0;
}
