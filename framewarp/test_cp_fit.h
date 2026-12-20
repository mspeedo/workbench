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
    assert(exposure(a.data(),b.data())==0);
    for(unsigned i=0;i<W*H;++i){
        float v=.03f+float(i%64)*.003f;
        for(int j=0;j<3;++j){a[i].c[j]=fp16(v);b[i].c[j]=pq(v*435);}
    }
    const float v=exposure(a.data(),b.data());
    assert(v>1.08f && v<1.12f);
    for(auto& px:b)px.c[3]=fp16(1);
    assert(exposure(a.data(),b.data())==0);
    Profile p;
    assert(!p.add(.8f) && !p.add(1.2f) && !p.add(1.f) && !p.count);
    assert(!p.add(1.08f) && !p.add(1.10f) && p.add(1.09f));
    p.advance();assert(p.scale>1 && p.scale<=1.0051f);
    for(int i=0;i<32;++i)p.advance();
    assert(p.scale==1.09f && !p.add(.8f));
}
}
