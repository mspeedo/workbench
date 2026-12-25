#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <algorithm>
namespace r2w::margin {
constexpr unsigned bins=3901,words=22+2*bins;
inline float unpack(uint32_t bits){float f;std::memcpy(&f,&bits,4);return f;}
inline double cm(unsigned i){return i<=1000 ? i*.01 : 10.+(i-1000)*.1;}
inline unsigned indexOf(double e){
    e=(std::min)(300.,std::abs(e));
    return unsigned(std::round(e<=10 ? e*100 : 1000+(e-10)*10));
}
struct Stats {
    std::array<uint64_t,bins> freq{};
    uint64_t n=0,invalid=0;
    double sum=0,absolute=0,under=0,over=0;
    void add(double e){
        ++n;++freq[indexOf(e)];sum+=e;absolute+=std::abs(e);
        under=(std::max)(under,-e);over=(std::max)(over,e);
    }
    double percentile(unsigned p)const{
        if(!n)return -1;
        uint64_t rank=(n*p+99)/100;
        for(unsigned i=0;i<bins;++i){if(rank<=freq[i])return cm(i);rank-=freq[i];}
        return -1;
    }
    double bias()const{return n?sum/n:0.;}
    double mae()const{return n?absolute/n:0.;}
};
struct Trial {
    unsigned shortCount=0,cappedShort=0,clipped=0;
    double largestGap=0,extra=0;
    void add(float peak,float ref,float cap,float pad){
        float z=peak+pad;
        if(z<=ref)++shortCount;
        if(z>cap)++clipped;
        const float applied=(std::min)(cap,z);
        if(applied<=ref)++cappedShort;
        largestGap=(std::max)(largestGap,100.*(ref-applied));
        extra+=(std::max)(0.,100.*(applied-ref));
    }
};
constexpr float pads[]={0.f,.01f,.02f,.05f};
struct Run {
    Stats pixels,frames;
    Trial trial[4]{};
    unsigned samples=0,worstToken=0,highToken=0,noReference=0,missing=0;
    float lastPeak=0,lastRef=0,lastCap=0;
    bool add(unsigned token,float ref,const uint32_t* raw,float cap,bool sampled){
        lastCap=cap;lastRef=ref;lastPeak=0;
        if(!raw){++missing;return false;}
        if(sampled){
            ++samples;pixels.invalid+=raw[12];
            pixels.under=(std::max)(pixels.under,100.*unpack(raw[13]));
            pixels.over=(std::max)(pixels.over,100.*unpack(raw[14]));
            for(unsigned s=0;s<2;++s){
                const auto* hist=raw+22+s*bins;
                const uint64_t total=uint64_t(raw[15+2*s])+(uint64_t(raw[16+2*s])<<32);
                pixels.sum+=(s?-1.:1.)*total*.0001;
                pixels.absolute+=total*.0001;
                for(unsigned i=0;i<bins;++i){
                    pixels.n+=hist[i];pixels.freq[i]+=hist[i];
                }
            }
        }
        const float peak=unpack(raw[8]);
        if(!(peak>0 && peak<=3) || raw[9]<256 || raw[10]>raw[9]/20){++frames.invalid;return false;}
        lastPeak=peak;
        if(!(ref>0 && ref<=3)){++noReference;return false;}
        const double delta=100.*(peak-ref);
        bool record=false;
        if(-delta>frames.under){worstToken=token;record=true;}
        if(delta>frames.over){highToken=token;record=true;}
        frames.add(delta);
        for(unsigned i=0;i<4;i++)trial[i].add(peak,ref,cap,pads[i]);
        return record;
    }
};
inline Run run;
}
