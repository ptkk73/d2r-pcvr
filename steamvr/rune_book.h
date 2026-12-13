#pragma once
#include <memory>
#include <string>
#include <vector>

namespace framevr::runeguide {
struct Page {
    std::string name,bases,order;
    unsigned level;
    std::vector<std::string> stats,bonuses;
};
using Book=std::vector<Page>;
inline constexpr int PerPage=18, List=-1, Controls=-2, Turn=-3;
}
