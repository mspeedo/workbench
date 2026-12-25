#pragma once
#include <array>
#include <cstdint>
#include <algorithm>
namespace r2w::validation {
struct Timing {
    unsigned n=0;
    double sum=0,maximum=0;
    std::array<unsigned,1001> us{};
    void add(double ms){
        if(!(ms>=0))return;
        sum+=ms;++n;maximum=(std::max)(ms,maximum);
        ++us[unsigned((std::min)(1000.,ms*1000.+.5))];
    }
    double mean()const{return n?sum/n:-1.;}
    // Last bin represents >= 1 ms.
    double p95()const{
        if(!n)return -1;
        unsigned rank=n-n/20;
        for(unsigned i=0;i<us.size();++i){if(rank<=us[i])return .001*i;rank-=us[i];}
        return -1;
    }
};
struct Results {
    unsigned total=0,noSnapshot=0,noReference=0,unreliable=0,paired=0,under=0,over=0;
    unsigned worstUnder=0,worstOver=0,ref=0,value=0,token=0,worstUnderToken=0,worstOverToken=0;
    unsigned remapFrames=0,remapWorst=0,remapPeak=0,remapComparable=0,remapWorstCm=0;
    uint64_t remapPixels=0,remapBad=0,absSum=0;
    std::array<unsigned,301> error{};
    Timing copy,compute,combined,direct;
    unsigned directValid=0,directRead=0;
    unsigned p95()const{
        unsigned rank=paired-paired/20;
        for(unsigned i=0;i<error.size();++i){if(rank<=error[i])return i;rank-=error[i];}
        return 300;
    }
    bool add(unsigned frame,unsigned gun,unsigned hand,const uint32_t* v,bool mapped){
        ++total;token=frame;ref=gun&&hand?(std::max)(gun,hand):0;
        value=0;
        if(!v){++noSnapshot;return false;}
        if(mapped && v[5]){
            ++remapFrames;remapPeak=v[4];remapPixels+=v[5];remapBad+=v[6];remapWorst=(std::max)(remapWorst,v[7]);
            if(ref && remapPeak){
                ++remapComparable;
                remapWorstCm=(std::max)(remapWorstCm,(std::max)(ref,remapPeak)-(std::min)(ref,remapPeak));
            }
        }
        if(!v[0] || v[0]>300 || v[1]<256 || v[2]>v[1]/20){++unreliable;return false;}
        value=v[0];
        if(!ref){++noReference;return false;}
        ++paired;
        const unsigned delta=(std::max)(value,ref)-(std::min)(value,ref);
        ++error[delta];absSum+=delta;
        if(value<ref){
            if(delta>2)++under;
            if(delta>worstUnder){worstUnder=delta;worstUnderToken=frame;return true;}
        }else{
            if(delta>2)++over;
            if(delta>worstOver){worstOver=delta;worstOverToken=frame;return true;}
        }
        return false;
    }
};
inline Results stats;
}
