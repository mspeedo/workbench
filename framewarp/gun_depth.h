#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <mutex>
#include <cstdint>

namespace r2w::gun_depth {
// Centimetre upper edges 1..300, then overflow (including invalid depth).
constexpr unsigned bins=301, bytes=2*bins*4, goal=15;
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
    unsigned n=0,rejected=0;
    std::array<unsigned,goal> core{},edge{},peak{};
    Reading last{};
    bool add(const uint32_t* h){
        const auto all=summarize(h), inner=summarize(h+bins);
        last=inner;
        if(inner.count<256 || inner.overflow>inner.count/20 || all.count<inner.count){
            ++rejected;return false;
        }
        if(n>=goal)return false;
        core[n]=inner.tail;edge[n]=all.tail;peak[n]=inner.peak;++n;
        return true;
    }
    unsigned median(std::array<unsigned,goal> a)const{
        if(!n)return 0;
        std::sort(a.begin(),a.begin()+n);
        return a[n/2];
    }
};
inline std::mutex guard;
inline Series result;
inline std::atomic<bool> running{false};
inline std::atomic<unsigned> batch{0},depthFrames{0},matched{0},tooMany{0};
}
