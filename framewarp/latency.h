#pragma once
#include <atomic>
#include <cstdint>
namespace r2w::latency {
struct Reports {
    int64_t first=0,sum=0;
    unsigned n=0;
    void add(int64_t t){
        if(!n)first=t;
        sum+=t-first;++n;
    }
    int64_t mean()const{return n?first+sum/n:0;}
};
struct Sample {
    int64_t input=0,submit=0,finish=0,refresh=0;
    unsigned count=0;
    uint32_t id=0;
    bool tagged=false;
    uint64_t frame=0;
    int64_t trace=0;
    unsigned row=0;
};
struct Average {
    double present=0,display=0;
    unsigned packets=0,shown=0,frames=0,matches=0;
    void add(const Sample& s,double ms){
        if(!s.count)return;
        packets+=s.count;++frames;
        present+=double(s.finish-s.input)*ms*s.count;
        if(s.refresh){
            shown+=s.count;++matches;
            display+=double(s.refresh-s.input)*ms*s.count;
        }
    }
};
struct Window {
    static constexpr unsigned capacity=2048;
    Sample samples[capacity]{};
    unsigned head=0,size=0;
    int64_t through=0,previous=0;
    bool haveId=false;
    uint32_t lastId=0;
    void reset(){head=size=0;through=previous=0;haveId=false;}
    // Count each packet only when its whole displacement has entered the
    // sampled timeline. No backfill on first use or after a skipped warp.
    int64_t advance(int64_t end,int64_t now,int64_t hz){
        const auto start=through;
        bool continuous=previous && now>=previous && now-previous<=hz/4;
        previous=end?now:0;
        if(!continuous){through=end;return 0;}
        if(end<=start)return 0;
        through=end;return start;
    }
    Sample& push(Sample s,bool idOK,uint32_t id){
        s.tagged=idOK && (!haveId || lastId!=id);
        if(idOK){lastId=id;haveId=true;}
        s.id=id;
        auto& dst=samples[head];dst=s;head=(head+1)%capacity;
        if(size<capacity)++size;
        return dst;
    }
    Sample* match(uint32_t id,int64_t sync,int64_t now,int64_t hz){
        for(unsigned i=0;i<size && i<128;++i){
            auto& s=samples[(head+capacity-1-i)%capacity];
            if(now-s.finish>hz)break;
            if(s.tagged && s.id==id){
                if(!s.count || s.refresh || sync<s.submit || sync>now)return nullptr;
                s.refresh=sync;return &s;
            }
        }
        return nullptr;
    }
    Average summarize(int64_t now,int64_t hz)const{
        Average a{};
        for(unsigned i=0;i<size;++i){
            const auto& s=samples[(head+capacity-1-i)%capacity];
            if(now-s.finish>2*hz)break;
            a.add(s,1000./double(hz));
        }
        return a;
    }
};
inline std::atomic<bool> show{false};
inline std::atomic<int> presentUs{-1},refreshUs{-1};
inline std::atomic<unsigned> frames{0},matches{0};
inline std::atomic<int64_t> lastUpdate{0};
}
