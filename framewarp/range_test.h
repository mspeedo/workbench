#pragma once
#include <array>
#include <cstdint>
#include <algorithm>
namespace r2w::depth_range {
// [0,.9) in .001 bins, [.9,1) in .0001 bins, then 1 and invalid.
constexpr unsigned bins=1902, stride=3*bins, train=5;
inline double edge(unsigned i){
    return i<900 ? i*.001 : i>=1900 ? 1.0 : .9+(i-900)*.0001;
}
struct Range { unsigned lo=900,hi=1900; };
struct Score {
    uint64_t gun=0,hand=0,hitGun=0,hitHand=0,fp=0;
    double precision()const{return hitGun+hitHand+fp?100.*(hitGun+hitHand)/(hitGun+hitHand+fp):0.;}
    double recall()const{return gun+hand?100.*(hitGun+hitHand)/(gun+hand):0.;}
    void count(const uint32_t* h,Range r){
        for(unsigned i=0;i<bins;++i){
            gun+=h[bins+i];hand+=h[2*bins+i];
            if(i>=r.lo && i<=r.hi){
                fp+=h[i];hitGun+=h[bins+i];hitHand+=h[2*bins+i];
            }
        }
    }
};
struct Test {
    std::array<int64_t,bins> weight{};
    unsigned seen=0,validations=0;
    Range band{};
    bool fitted=false;
    Score fixed{},held{},latest{};
    int64_t stamp=0;
    void add(const uint32_t* h,int64_t time){
        Score raw;raw.count(h,{});
        if(raw.gun+raw.hand<256)return;
        stamp=time;
        if(seen<train){
            ++seen;
            // Minimize false positives + missed foreground over a single interval.
            int64_t best=0,sum=0;
            unsigned start=0;
            for(unsigned i=0;i<bins-1;++i){
                weight[i]+=int64_t(h[bins+i])+h[2*bins+i]-h[i];
                sum+=weight[i];
                if(sum>best){best=sum;band={start,i};}
                if(sum<=0){sum=0;start=i+1;}
            }
            fitted=best>0;
            return;
        }
        ++validations;
        fixed.count(h,{});
        latest={};
        if(fitted){held.count(h,band);latest.count(h,band);}
    }
};
inline Test nativeTest,streamTest;
}
