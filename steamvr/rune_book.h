#pragma once
#include <memory>
#include <string>
#include <vector>

namespace framevr::runeguide {
struct Page {
    std::string name,bases,order;
    unsigned level;
    std::vector<int> sockets;
    std::vector<std::string> stats,bonuses;
};
using Book=std::vector<Page>;
inline constexpr int PerPage=14;
struct Browser {
    bool open=false,only=false;
    int page=0,entry=-1,hover=0;
    bool operator==(const Browser&)const=default;
};
}
