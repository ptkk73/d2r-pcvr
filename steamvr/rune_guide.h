#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

namespace framevr::runeguide {
// The tooltip hook publishes values only. Inventory access stays on the UI thread.
inline std::atomic<bool> browsing{false},inventoryOpen{false};
inline std::atomic<uint64_t> hoveredTarget{0};
inline std::atomic<uint64_t> hoveredAt{0};
inline std::atomic<uint64_t> groundTarget{0};
inline std::atomic<uint64_t> groundAt{0};
inline uint64_t Hover(uint64_t now,bool ground) {
    if(ground) {
        const auto at=groundAt.load();
        return at&&now>=at&&now-at<300?groundTarget.load():0;
    }
    const auto at=hoveredAt.load();
    return at&&now>=at&&now-at<250?hoveredTarget.load():0;
}
struct Snapshot {
    uint64_t session=0;
    uint32_t itemClass=0;
    int rune=0,sockets=0;
    std::string types;
    bool Preview()const{return rune||!types.empty();}
    std::array<int,34> counts{};
    bool known=false;
    bool operator==(const Snapshot&)const=default;
};
inline std::mutex guard;
inline Snapshot shown;
inline void Publish(const Snapshot& value) {
    std::lock_guard lock(guard);
    shown=value;
}
inline Snapshot Stock(uint64_t session) {
    std::lock_guard lock(guard);
    if(!session||shown.session!=session)return {};
    auto stock=shown;
    stock.itemClass=0;stock.rune=stock.sockets=0;stock.types.clear();
    return stock;
}
inline Snapshot Current(uint64_t session,uint64_t now,bool ground) {
    const auto id=Hover(now,ground);
    if(!session||!id)return {};
    std::lock_guard lock(guard);
    return shown.session==session&&shown.itemClass==uint32_t(id)&&shown.sockets==int(id>>32)?shown:Snapshot{};
}
}
