#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace r2w::cp_fit {
using RGB=std::array<float,3>;
using Gains=std::array<RGB,2>;
// Channel medians from three logged HDR10 fits on the target setup.
constexpr Gains baseline{{{372.10f,414.39f,262.97f},{224.81f,210.49f,143.19f}}};
inline float half(uint16_t h){
    unsigned e=(h>>10)&31,m=h&1023;
    if(!e)return (h&32768?-1.f:1.f)*float(m)/16777216.f;
    if(e==31)return 0;
    uint32_t u=(uint32_t(h&32768)<<16)|((e+112u)<<23)|(m<<13);
    float v;std::memcpy(&v,&u,sizeof v);return v;
}
inline RGB wide(float r,float g,float b){
    return {.627404f*r+.329283f*g+.043313f*b,
            .069097f*r+.919540f*g+.011363f*b,
            .016391f*r+.088013f*g+.895596f*b};
}
}
