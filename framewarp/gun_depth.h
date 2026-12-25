#pragma once
#include "range_test.h"
#include "validate.h"
#include "margin.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <cstdint>

namespace r2w::gun_depth {
// Centimetre upper edges 1..300, then overflow (including invalid depth).
constexpr unsigned bins=301, baseWords=4*bins+3, validationBase=baseWords+2*depth_range::stride, bytes=(validationBase+margin::words)*4, goal=15;
struct Reading {
    unsigned count=0,tail=0,peak=0,overflow=0;
};
inline Reading summarize(const uint32_t* h){
    Reading r;
    r.overflow=h[bins-1];
    for(unsigned i=0;i<bins-1;++i){
        r.count+=h[i];
        if(h[i])r.peak=i+1;
    }
    // Discard the farthest 0.1% for the robust reading only.
    unsigned skip=r.count/1000;
    for(unsigned i=bins-1;i>0;--i){
        if(h[i-1]>skip){r.tail=i;break;}
        skip-=h[i-1];
    }
    return r;
}
struct Series {
    unsigned n=0,rejected=0,cursor=0,current=0;
    std::array<unsigned,goal> core{},edge{},peak{};
    Reading last{};
    bool add(const uint32_t* h){
        const auto all=summarize(h), inner=summarize(h+bins);
        last=inner;current=0;
        if(inner.count<256 || inner.overflow>inner.count/20 || all.count<inner.count){
            ++rejected;return false;
        }
        current=inner.peak;
        core[cursor]=inner.tail;edge[cursor]=all.tail;peak[cursor]=inner.peak;
        cursor=(cursor+1)%goal;
        if(n<goal)++n;
        return true;
    }
    unsigned median(std::array<unsigned,goal> a)const{
        if(!n)return 0;
        std::sort(a.begin(),a.begin()+n);
        return a[n/2];
    }
};
inline std::mutex guard;
inline Series result,hands;
inline unsigned outside=0,tooDeep=0,frames=0;
inline float activeLimit=0;
inline int64_t stamp=0;
inline std::atomic<bool> showHud{true};
inline std::atomic<bool> running{false};
inline std::atomic<unsigned> batch{0},depthFrames{0},matched{0},tooMany{0};
}
