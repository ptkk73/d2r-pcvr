#pragma once
#include <array>
#include <vector>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <set>
#include <map>
#include <memory>

namespace framevr::runeguide {
// Frame thread publishes only laser coordinates. Resolve the cells and
// their items together on the UI thread, without retaining native pointers.
struct Pointer {
    uint64_t at=0;
    float x=0,y=0; // 3840-wide native controller layout
    int tab=-1,page=0;
};
inline std::mutex pointerLock;
inline Pointer pointer;
inline void Point(Pointer p){std::lock_guard lock(pointerLock);pointer=p;}
inline Pointer Laser(){std::lock_guard lock(pointerLock);return pointer;}
inline std::atomic<bool> browsing{false},inventoryOpen{false};
// [collection] rune_guide (vrcam.cpp, read live): 0 turns the guide off whole - no tag on a
// hovered item, no guide, no browser, no counting and no wishlist beams.
inline std::atomic<bool> enabled{true};
inline std::atomic<uint64_t> hoveredTarget{0};
// When the laser last lay on an item in the menu (GetTickCount64): its description is up.
inline std::atomic<uint64_t> itemHoveredAt{0};
inline std::atomic<uint64_t> hoveredAt{0};
inline std::atomic<uint64_t> groundTarget{0};
inline std::atomic<uint64_t> groundAt{0};
inline uint64_t Hover(uint64_t now,bool ground) {
    if(ground) {
        const auto at=groundAt.load();
        return at&&(now<at||now-at<600)?groundTarget.load():0;
    }
    const auto at=hoveredAt.load();
    return at&&(now<at||now-at<450)?hoveredTarget.load():0;
}
struct Pins {
    uint64_t profile=0;
    std::set<uint32_t> ids;
    bool saveFailed=false;
    bool operator==(const Pins&)const=default;
};
inline std::mutex pinLock;
inline Pins pins;
inline bool dirty=false;
inline Pins Pinned(){std::lock_guard lock(pinLock);return pins;}
inline void Toggle(uint64_t profile,uint32_t id){
    std::lock_guard lock(pinLock);
    if(!profile||pins.profile!=profile)return;
    if(!pins.ids.erase(id))pins.ids.insert(id);
    dirty=true;
}
// The server scan only sees immutable value data, never collection or UI state.
struct Wishlist {
    uint64_t session=0;
    std::array<bool,34> missing{};
    std::map<uint32_t,unsigned> bases; // class ID -> permitted socket count bits
};
inline std::mutex wishLock;
inline std::shared_ptr<const Wishlist> wishes;
inline std::shared_ptr<const Wishlist> Wishes(){
    std::lock_guard lock(wishLock);
    return wishes;
}
inline void PublishWishes(std::shared_ptr<const Wishlist> value){
    std::lock_guard lock(wishLock);
    wishes=std::move(value);
}
// Indexed by the rune produced. The six gem colors repeat every grade.
// Flawless amethyst uses gzv in the game tables.
inline constexpr const char* GemCodes[]={
    "gcy","gcv","gcb","gcr","gcg","gcw",
    "gfy","gfv","gfb","gfr","gfg","gfw",
    "gsy","gsv","gsb","gsr","gsg","gsw",
    "gly","gzv","glb","glr","glg","glw"
};
inline int GemIndex(uint32_t code){
    if((code&255)!='g')return 0;
    for(int i=0;i<24;++i){
        const auto* c=GemCodes[i];
        if(char(code>>8)==c[1]&&char(code>>16)==c[2])return 11+i;
    }
    return 0;
}
struct Roll {
    std::string label,suffix;
    int low=0,high=0,value=0,scale=1;
    bool known=false,negative=false;
    std::string code,param;   // its runes.txt property and parameter: the guide words it in the game's language
    bool operator==(const Roll&)const=default;
};
struct Evaluation {
    std::string name,message;
    std::vector<Roll> rolls;
    uint32_t record=0;   // the runeword's Runes row: the guide names it in the game's language
    bool operator==(const Evaluation&)const=default;
};
struct Snapshot {
    Evaluation evaluation;
    uint64_t session=0;
    uint64_t target=0;
    uint32_t itemClass=0;
    int quality=0,itemLevel=0,maximum=0;
    std::array<int,5> limits{}; // caps and inclusive thresholds: cap, level, cap, level, cap
    Pins pinned;
    int rune=0,sockets=0;
    std::string types;
    bool interactive=false;
    // hint: only the small tag beside the item; the guide opens on a trigger
    // pull on it. ground: a floor item, which opens nothing until picked up.
    bool hint=false,ground=false;
    bool Preview()const{return rune||!types.empty()||!evaluation.name.empty();}
    std::array<int,34> counts{};
    std::array<int,35> gems{};
    bool known=false;
    bool operator==(const Snapshot&)const=default;
};
inline std::mutex guard;
inline Snapshot shown;
inline uint64_t publishedAt=0;
inline bool publishedGround=false;
inline void Publish(const Snapshot& value,uint64_t now=0,bool ground=false) {
    std::lock_guard lock(guard);
    shown=value;publishedAt=now;publishedGround=ground;
}
inline Snapshot Stock(uint64_t session) {
    Snapshot stock;
    {
        std::lock_guard lock(guard);
        if(session&&shown.session==session){
            stock.session=session;
            stock.counts=shown.counts;
            stock.gems=shown.gems;
            stock.known=shown.known;
        }
    }
    stock.pinned=Pinned();
    return stock;
}
inline Snapshot Current(uint64_t session,uint64_t now,bool ground) {
    if(!session)return {};
    std::lock_guard lock(guard);
    // Do not re-sample the hook here. Its next frame may already be on
    // another widget while this UI-thread snapshot is still being painted.
    return shown.session==session&&publishedGround==ground&&publishedAt&&
        (now<publishedAt||now-publishedAt<650)?shown:Snapshot{};
}
}
