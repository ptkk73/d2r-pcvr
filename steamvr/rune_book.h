#pragma once
#include <memory>
#include <string>
#include <vector>

namespace framevr::runeguide {
struct Page {
    std::string name,bases,order;
    unsigned level,id;
    std::string accepted;
    std::string ladder;   // "Ladder seasons 3-14 only"; empty when the game ties it to no season
    std::vector<int> sockets;
    std::vector<std::string> stats,bonuses;
};
using Book=std::vector<Page>;
inline constexpr int PerPage=10;
struct Browser {
    bool open=false,only=false,almost=false,pinned=false,levelOnly=false,picker=false;
    bool cubeOnly=false;
    int cubePage=-1;
    unsigned level=0;
    int kind=0,sockets=0,rune=0;
    int page=0,entry=-1,hover=0;
    bool operator==(const Browser&)const=default;
};
}
