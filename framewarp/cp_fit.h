#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace r2w::cp_fit {
// Same-camera snapshots. No reticle pixels or animation history are compared.
constexpr unsigned W=128,H=96,bytes=W*H*8;
using RGB=std::array<float,3>;
using Gains=std::array<RGB,2>;
struct Pixel { uint16_t c[4]; };
// Channel medians from three logged HDR10 fits on the target setup.
constexpr Gains baseline{{{372.10f,414.39f,262.97f},{224.81f,210.49f,143.19f}}};
inline float half(uint16_t h){
    unsigned e=(h>>10)&31,m=h&1023;
    if(!e)return (h&32768?-1.f:1.f)*float(m)/16777216.f;
    if(e==31)return 0;
    uint32_t u=(uint32_t(h&32768)<<16)|((e+112u)<<23)|(m<<13);
    float v;std::memcpy(&v,&u,sizeof v);return v;
}
inline float nits(uint16_t h){
    const float p=std::pow(std::clamp(half(h),0.f,1.f),32.f/2523.f);
    return 10000.f*std::pow((std::max)(0.f,p-3424.f/4096.f)/(2413.f/128.f-2392.f/128.f*p),16384.f/2610.f);
}
// Estimate only the local exposure, not chromaticity. Avoid shadows, highlights,
// HUD and strongly saturated pixels. Never learn from a changing reticle.
inline float exposure(const Pixel* scene,const Pixel* output){
    std::array<float,W*H/64> ratios{};
    unsigned count=0;
    for(unsigned y=4;y<H;y+=8)for(unsigned x=4;x<W;x+=8){
        const auto& a=scene[y*W+x];const auto& b=output[y*W+x];
        if(b.c[3]>0x2800)continue;
        float r=half(a.c[0]),g=half(a.c[1]),bl=half(a.c[2]);
        float linear=.2126f*r+.7152f*g+.0722f*bl;
        if(linear<.018f || linear>.55f || (std::min)({r,g,bl})<linear*.35f)continue;
        float pq=.2627f*nits(b.c[0])+.6780f*nits(b.c[1])+.0593f*nits(b.c[2]);
        if(pq<4 || pq>240)continue;
        ratios[count++]=pq/linear;
    }
    if(count<32)return 0;
    std::sort(ratios.begin(),ratios.begin()+count);
    const float middle=ratios[count/2];
    if(middle<160 || middle>850 || ratios[3*count/4]-ratios[count/4]>.30f*middle)return 0;
    return std::clamp(middle/395.f,.80f,1.20f);
}
struct Profile {
    float samples[3]{},scale=1.f,target=1.f;
    unsigned count=0;
    bool add(float value){
        if(!value || count>=3)return false;
        samples[count++]=value;
        if(count<3)return false;
        std::sort(samples,samples+3);
        if(samples[2]-samples[0]>.12f){count=0;return false;}
        target=samples[1];return true;
    }
    void advance(){
        scale+=std::clamp(target-scale,-.005f,.005f);
    }
};
}
