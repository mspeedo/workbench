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
// Both measurements must be in the same primaries. Compare the encoded
// output with the predicted scene color, never with a neutral grey target.
inline RGB wide(float r,float g,float b){
    return {.627404f*r+.329283f*g+.043313f*b,
            .069097f*r+.919540f*g+.011363f*b,
            .016391f*r+.088013f*g+.895596f*b};
}
inline float luma(const RGB& x){return .2627f*x[0]+.6780f*x[1]+.0593f*x[2];}
constexpr RGB unity{1.f,1.f,1.f};
struct Estimate {
    float exposure=0;
    RGB tint=unity;
    bool color=false;
};
struct Samples {
    std::array<float,W*H/64> v{};
    unsigned n=0;
    void push(float f){v[n++]=f;}
    float median(float spread){
        if(n<32)return 0;
        std::sort(v.begin(),v.begin()+n);
        return v[3*n/4]-v[n/4]<=spread*v[n/2]?v[n/2]:0;
    }
};
inline Estimate measure(const Pixel* scene,const Pixel* output){
    Samples light,channels[3];
    for(unsigned y=4;y<H;y+=8)for(unsigned x=4;x<W;x+=8){
        const auto& a=scene[y*W+x];const auto& b=output[y*W+x];
        if(b.c[3]>0x2800)continue; // HUD coverage
        float r=half(a.c[0]),g=half(a.c[1]),bl=half(a.c[2]);
        const RGB src=wide(r,g,bl);
        const float linear=luma(src);
        const float weakest=(std::min)({r,g,bl});
        if(linear<.018f || linear>.55f || weakest<linear*.35f)continue;
        const RGB dst{nits(b.c[0]),nits(b.c[1]),nits(b.c[2])};
        const float pq=luma(dst);
        if(pq<4 || pq>240)continue;
        const float gain=pq/linear;
        light.push(gain);
        // Only well-exposed, low-saturation samples inform hue. Dividing by
        // the local luminance gain removes exposure and much of the tone curve.
        if(weakest<linear*.70f || (std::max)({r,g,bl})>linear*1.35f ||
           pq<8 || pq>180 || gain<160 || gain>850)continue;
        RGB ratio{};
        for(unsigned j=0;j<3;++j)ratio[j]=dst[j]/(src[j]*gain);
        if(*std::min_element(ratio.begin(),ratio.end())<.65f ||
           *std::max_element(ratio.begin(),ratio.end())>1.45f)continue;
        for(unsigned j=0;j<3;++j)channels[j].push(ratio[j]);
    }
    const float middle=light.median(.30f);
    if(middle<160 || middle>850)return {};
    Estimate result;
    result.exposure=std::clamp(middle/395.f,.80f,1.20f);
    RGB tint{};
    for(unsigned j=0;j<3;++j){
        tint[j]=channels[j].median(.09f);
        if(!tint[j])return result;
    }
    const float norm=luma(tint);
    for(unsigned j=0;j<3;++j)result.tint[j]=std::clamp(tint[j]/norm,.84f,1.16f);
    result.color=true;
    return result;
}
struct Profile {
    Estimate samples[3]{};
    RGB scale=unity,target=unity,tint=unity;
    unsigned count=0;
    bool settled=false;
    static float median(float a,float b,float c){
        return std::clamp(c,(std::min)(a,b),(std::max)(a,b));
    }
    static bool agree(float a,float b,float c,float tolerance){
        return (std::max)({a,b,c})-(std::min)({a,b,c})<=tolerance;
    }
    bool add(const Estimate& sample){
        if(!sample.exposure){count=0;return false;}
        samples[count++]=sample;
        if(count<3)return false;
        const auto& a=samples[0];const auto& b=samples[1];const auto& c=samples[2];
        count=0;
        if(!agree(a.exposure,b.exposure,c.exposure,.12f))return false;
        bool rgb=a.color && b.color && c.color;
        for(unsigned j=0;j<3;++j)
            rgb=rgb && agree(a.tint[j],b.tint[j],c.tint[j],.055f);
        // Preserve the last trusted hue when only luminance is reliable.
        if(rgb)for(unsigned j=0;j<3;++j)
            tint[j]=median(a.tint[j],b.tint[j],c.tint[j]);
        const float gain=median(a.exposure,b.exposure,c.exposure);
        RGB next{};
        float change=0;
        for(unsigned j=0;j<3;++j){
            next[j]=std::clamp(gain*tint[j],.72f,1.30f);
            change=(std::max)(change,std::abs(next[j]-target[j]));
        }
        if(settled && change<.018f)return false;
        settled=true;target=next;
        return true;
    }
    void advance(){
        float delta=0;
        for(unsigned j=0;j<3;++j)delta=(std::max)(delta,std::abs(target[j]-scale[j]));
        // Move all channels together so they reach the new color simultaneously.
        const float step=delta>.004f?.004f/delta:1.f;
        for(unsigned j=0;j<3;++j)scale[j]+=(target[j]-scale[j])*step;
    }
};
}
