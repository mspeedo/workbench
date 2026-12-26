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
struct Calibration {
    uint64_t gpu=0,frequency=0;
    int64_t cpu=0;
    int64_t convert(uint64_t tick,int64_t hz)const{
        if(!frequency || !cpu || !tick || tick<gpu || (tick-gpu)/frequency>=4)return 0;
        return cpu+int64_t(double(tick-gpu)*hz/frequency+.5);
    }
};
struct Sample {
    int64_t input=0,submit=0,finish=0,refresh=0,gpu=0;
    unsigned count=0,displayCount=0,gpuCount=0;
    int64_t displayInput=0,gpuInput=0;
    uint32_t id=0;
    bool tagged=false,eligible=false;
    uint64_t frame=0,serial=0,segment=0;
    int64_t trace=0;
    unsigned row=0;
};
struct Average {
    double present=0,display=0,gpu=0;
    unsigned packets=0,shown=0,frames=0,matches=0,gpuFrames=0,gpuPackets=0,eligible=0;
    void add(const Sample& s,double ms){
        if(s.eligible)++eligible;
        if(s.count){
            packets+=s.count;++frames;
            present+=double(s.finish-s.input)*ms*s.count;
        }
        if(s.displayCount){
            shown+=s.displayCount;++matches;
            display+=double(s.refresh-s.displayInput)*ms*s.displayCount;
        }
        if(s.gpuCount){
            gpuPackets+=s.gpuCount;++gpuFrames;
            gpu+=double(s.gpu-s.gpuInput)*ms*s.gpuCount;
        }
    }
};
struct Window {
    static constexpr unsigned capacity=2048;
    Sample samples[capacity]{};
    unsigned head=0,size=0;
    int64_t through=0,previous=0;
    uint64_t segment=0,displayThrough=0,gpuThrough=0;
    bool haveId=false;
    uint32_t lastId=0;
    void reset(){head=size=0;through=previous=0;haveId=false;displayThrough=gpuThrough=0;++segment;}
    int64_t advance(int64_t end,int64_t now,int64_t hz){
        const auto start=through;
        bool continuous=previous && now>=previous && now-previous<=hz/4;
        previous=end?now:0;
        if(!continuous || !end){++segment;through=end;return 0;}
        if(end<=start)return 0;
        through=end;return start;
    }
    Sample& push(Sample s,bool idOK,uint32_t id){
        s.tagged=idOK && (!haveId || lastId!=id);
        if(idOK){lastId=id;haveId=true;}
        s.segment=segment;s.id=id;
        auto& dst=samples[head];dst=s;head=(head+1)%capacity;
        if(size<capacity)++size;
        return dst;
    }
    // Independent report cursors. A later observed picture can carry movement
    // whose earlier picture never appeared in the corresponding statistics.
    Sample* complete(bool display,uint64_t key,int64_t when,int64_t now,int64_t hz){
        auto& cursor=display?displayThrough:gpuThrough;
        for(unsigned i=0;i<size;++i){
            auto& s=samples[(head+capacity-1-i)%capacity];
            if(now-s.finish>hz/2 || s.serial<=cursor)break;
            if(display?(!s.tagged || s.id!=key):s.serial!=key)continue;
            if(!s.eligible || when<s.submit || when>now)return nullptr;
            int64_t total=0;unsigned n=0;
            for(unsigned j=i;j<size;++j){
                const auto& x=samples[(head+capacity-1-j)%capacity];
                if(x.serial<=cursor || x.segment!=s.segment)break;
                if(x.count && x.input<=when && when-x.input<hz/2){
                    total+=(when-x.input)*x.count;n+=x.count;
                }
            }
            cursor=s.serial;
            if(!n)return nullptr;
            if(display){s.refresh=when;s.displayCount=n;s.displayInput=when-total/n;}
            else{s.gpu=when;s.gpuCount=n;s.gpuInput=when-total/n;}
            return &s;
        }
        return nullptr;
    }
    Average summarize(int64_t now,int64_t hz)const{
        Average a{};
        for(unsigned i=0;i<size;++i){
            const auto& s=samples[(head+capacity-1-i)%capacity];
            if(now-s.finish>hz)break;
            a.add(s,1000./double(hz));
        }
        return a;
    }
};
inline std::atomic<bool> show{false},baseline{false};
inline std::atomic<int> presentUs{-1},refreshUs{-1},gpuUs{-1};
inline std::atomic<unsigned> frames{0},matches{0},gpuFrames{0};
inline std::atomic<int64_t> lastUpdate{0};
}
