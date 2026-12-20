#pragma once
#include "src/cp_fit.h"
#include <cassert>
namespace sight_tests {
using namespace r2w::cp_fit;
inline uint16_t fp16(float x){
    unsigned lo=0,hi=15360;
    while(lo<hi){
        unsigned mid=(lo+hi)/2;
        if(half(uint16_t(mid))<x)lo=mid+1;else hi=mid;
    }
    return uint16_t(lo);
}
inline uint16_t pq(float x){
    float p=std::pow(x/10000.f,2610.f/16384.f);
    return fp16(std::pow((3424.f+2413.f*p*32)/(4096.f+2392.f*p*32),2523.f/32.f));
}
inline void test(){
    static std::array<Pixel,W*H> a{},b{};
    assert(!measure(a.data(),b.data()).exposure);
    auto render=[&](RGB color,RGB gains){
        for(unsigned i=0;i<W*H;++i){
            float v=.04f+float(i%64)*.003f;
            auto src=wide(color[0]*v,color[1]*v,color[2]*v);
            for(unsigned j=0;j<3;++j){
                a[i].c[j]=fp16(v*color[j]);b[i].c[j]=pq(src[j]*gains[j]);
            }
        }
        return measure(a.data(),b.data());
    };
    const auto neutral=render({1.15f,1.f,.82f},{435,435,435});
    assert(neutral.color && neutral.exposure>1.08f && neutral.exposure<1.12f);
    for(auto c:neutral.tint)assert(std::abs(c-1)<.01f);
    const auto tint=render(unity,{440,395,350});
    assert(tint.color && tint.tint[0]>1.07f && tint.tint[2]<.90f);
    assert(!render({3,1,.1f},{395,395,395}).exposure);
    for(auto& px:b)px.c[3]=fp16(1);
    assert(!measure(a.data(),b.data()).exposure);
    Profile p;
    assert(!p.add({.8f}) && !p.add({1.2f}) && !p.add({1.f}) && !p.count);
    assert(!p.add(tint) && !p.add(tint) && p.add(tint));
    p.advance();assert(p.scale[0]>1 && p.scale[0]<=1.0041f && p.scale[2]<1);
    for(int i=0;i<100;++i)p.advance();
    assert(p.scale==p.target);
    const RGB previous=p.tint;
    assert(!p.add({.9f}) && !p.add({.9f}) && p.add({.9f}) && p.tint==previous);
    assert(!p.add(neutral) && !p.add(neutral) && p.add(neutral));
    assert(p.tint!=previous);
}
}
