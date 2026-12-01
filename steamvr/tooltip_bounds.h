#pragma once
#include <algorithm>
#include <cstdint>
namespace framevr::tooltip {
struct Rect {int32_t x,y,w,h;};
// Move both native text blocks together; never resize or truncate the text.
inline int Lift(Rect main,Rect extra,int height) {
    if(height<=0||main.w<=0||main.h<=0||main.w>16384||main.h>16384)return 0;
    int64_t top=main.y,bottom=int64_t(main.y)+main.h;
    if(extra.w>0&&extra.h>0&&extra.w<=16384&&extra.h<=16384) {
        top=std::min(top,int64_t(extra.y));bottom=std::max(bottom,int64_t(extra.y)+extra.h);
    }
    // Too tall: keep the top readable rather than pushing it above the canvas.
    return int(std::max<int64_t>(0,std::min(bottom-height+8,top-8)));
}
}
