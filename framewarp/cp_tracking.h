#pragma once
#include <cstdint>

namespace r2w::cp_tracking {
// A snapshot can outlive a burst. Frame IDs wrap, capture serials are local.
struct HudStamp {
    uint64_t serial = 0, fence = 0;
    uint32_t token = 0;
    bool indexed = false;
    bool writable(uint64_t done) const {
        return !serial || (fence && fence <= done);
    }
};

// At 2x, eight in-flight presents normally span four real HUDs.
// Allocate lazily. Under greater pressure the compositor can replay history.
constexpr int hudCapacity = 5;

template<class T, unsigned N>
int writableHud(const T (&pool)[N], int latest, int displayed, uint64_t completed,
                unsigned width, unsigned height) {
    int reuse=-1, spare=-1;
    for(unsigned i=0;i<N;++i) {
        const auto& e=pool[i];
        if(int(i)==latest || int(i)==displayed || e.recording || !e.writable(completed)) continue;
        // Prefer a completed allocation of the right size, oldest first.
        if(e.width==width && e.height==height) {
            if(reuse<0 || e.serial<pool[reuse].serial) reuse=int(i);
        } else if(spare<0 || e.serial<pool[spare].serial) spare=int(i);
    }
    return reuse>=0 ? reuse : spare;
}

template<class T, unsigned N>
int chooseHud(const T (&pool)[N], int latest, int displayed, uint32_t wanted) {
    if (latest < 0) return -1;
    const auto& last = pool[latest];
    int match = -1;
    for (unsigned i = 0; i < N; ++i) {
        const auto& e = pool[i];
        if (e.serial && e.indexed && e.token == wanted &&
            (match < 0 || e.serial > pool[match].serial)) match = int(i);
    }
    if (match >= 0) return match;
    // A missing camera token must never blank the display. Keep the last
    // composite when the producer runs ahead. Allow late captures to advance.
    if (displayed < 0) return latest;
    if (last.serial > pool[displayed].serial &&
        (!last.indexed || int32_t(last.token-wanted) < 0)) return latest;
    return displayed;
}

// In CP menus Reflex tokens keep advancing without interpolation. A stall,
// a repeated token or a single short batch is insufficient evidence.
struct MenuHandoff {
    uint32_t previous=0;
    unsigned singles=0;
    int64_t evaluation=0;
    bool active=false;

    bool observe(uint32_t token,unsigned place,unsigned size,bool reported,int64_t stamp) {
        if(place || reported || !stamp) {
            if(singles || active) *this={};
            return false;
        }
        if(stamp!=evaluation) *this={};
        if(active) return true;
        singles=(singles && token==previous+1u) ? singles+1 : 1;
        previous=token;
        evaluation=stamp;
        return singles>=3 && size==1;
    }
};

// A missing capture is different from a fresh HUD with no markers.
// Tolerate two missing classifications, then allow an empty scene to replace it.
struct HudHistory {
    uint64_t serial=0, epoch=0;
    unsigned misses=0;
    uint64_t lastMiss=0;
    bool ready=false;
    bool hold(uint64_t candidate,bool exact,bool missingMarkers) {
        if(!ready) return false;
        // Generated pictures, repeated captures and mismatched tokens cannot
        // advance the grace period. Only new matched real HUDs count.
        if(!exact || candidate<=serial || candidate==lastMiss) return true;
        if(missingMarkers && misses<2) {
            lastMiss=candidate;
            ++misses;
            return true;
        }
        return false;
    }
};

// Retain previous world anchors in their previous order. A moving actor
// can move a short distance between real frames. Prefer exact anchors first.
// Non-world rectangles already use rotation and never consume parallax slots.
template<class Box,class Previous>
unsigned prioritize(Box* boxes,unsigned count,const Previous* prior,unsigned oldCount,
                    unsigned limit,float w,float h) {
    unsigned used=0;
    auto less=[](const Box& a,const Box& b) {
        if(a.extra!=b.extra)return !a.extra;
        if(a.wx!=b.wx)return a.wx<b.wx;
        if(a.wy!=b.wy)return a.wy<b.wy;
        if(a.wz!=b.wz)return a.wz<b.wz;
        if(a.box.left!=b.box.left)return a.box.left<b.box.left;
        if(a.box.top!=b.box.top)return a.box.top<b.box.top;
        if(a.box.right!=b.box.right)return a.box.right<b.box.right;
        return a.box.bottom<b.box.bottom;
    };
    for(unsigned i=0;i<oldCount && used<limit;++i) {
        const auto& prev=prior[i];
        if(!prev.hasWorld)continue;
        unsigned best=count;
        float score=0.f;
        for(unsigned j=used;j<count;++j) {
            const auto& b=boxes[j];
            if(!b.hasWorld || b.extra!=prev.extra)continue;
            const float dx=b.wx-prev.wx,dy=b.wy-prev.wy,dz=b.wz-prev.wz;
            const float dist=dx*dx+dy*dy+dz*dz;
            if(!(dist<=.25f))continue;
            const float u=float(b.box.left)/w-prev.u0,v=float(b.box.top)/h-prev.v0;
            const float cost=dist+.001f*(u*u+v*v);
            if(best==count || cost<score || (cost==score && less(b,boxes[best]))) {
                best=j;score=cost;
            }
        }
        if(best<count) { const Box tmp=boxes[used];boxes[used]=boxes[best];boxes[best]=tmp;++used; }
    }
    while(used<limit && used<count) {
        unsigned best=count;
        for(unsigned j=used;j<count;++j)
            if(boxes[j].hasWorld && (best==count || less(boxes[j],boxes[best])))best=j;
        if(best==count)break;
        const Box tmp=boxes[used];boxes[used]=boxes[best];boxes[best]=tmp;++used;
    }
    return used;
}

constexpr uint64_t cname(const char* s) {
    uint64_t h=14695981039346656037ull;
    for(;*s;++s) h=(h^uint64_t(*s))*1099511628211ull;
    return h;
}
enum class Kind : uint8_t { None, Mappin, Plate, Damage, Total, Chatter };
constexpr Kind logicKind(uint64_t name) {
    if(name==cname("DamageDigitLogicController")) return Kind::Damage;
    if(name==cname("AccumulatedDamageDigitLogicController")) return Kind::Total;
    if(name==cname("ChatterLineLogicController")) return Kind::Chatter;
    return Kind::None;
}
constexpr bool nameplate(uint64_t name) {
    return name==cname("gameuiNpcNameplateGameController") || name==cname("NpcNameplateGameController");
}
// Prefer the preceding real ink token (-1) so an early N stays available for HUD N+1.
// Only if -1 is absent for 16 consecutive real frames while 0 or -2 is consistently
// present (sustained pipeline shift), fall back and snap back to -1 as soon as it returns.
struct InkPair {
    uint32_t lastFrame=0;
    unsigned missed=0;
    bool started=false;
    bool take(uint32_t frame,unsigned available,int* outOffset=nullptr) {
        if(started && frame==lastFrame)return false;
        if(available&1u) {
            missed=0;
            lastFrame=frame;
            started=true;
            if(outOffset)*outOffset=-1;
            return true;
        }
        if(available&6u) {
            if(missed<16)++missed;
            if(missed>=16) {
                lastFrame=frame;
                started=true;
                if(outOffset)*outOffset=(available&2u)?0:-2;
                return true;
            }
            return false;
        }
        missed=0;
        return false;
    }
};

// Copies all use the same source, destination and pixel coordinates.
// Drop contained rectangles without covering the gaps between unrelated HUD
// items. Bound the search so large combat batches stay linear in size.
template<class Box>
inline void appendCopy(Box* boxes,unsigned& used,Box next) {
    auto contains=[](const Box& outer,const Box& inner) {
        return outer.left<=inner.left && outer.right>=inner.right &&
               outer.top<=inner.top && outer.bottom>=inner.bottom;
    };
    const unsigned start=used>8 ? used-8 : 0;
    for(unsigned i=used;i>start;){
        auto& old=boxes[--i];
        if(contains(old,next))return;
        if(contains(next,old)){
            --used;
            if(i!=used)old=boxes[used];
        }
    }
    boxes[used++]=next;
}

struct Region {
    float x0,y0,x1,y1;
    float wx,wy,wz;
    bool text,extra,chatter,hasWorld;
};
struct Regions {
    uint32_t count=0,extras=0;
    // Only the prefix ending at count is initialized and consumed.
    Region regions[256];
    void append(float x,float y,float right,float bottom,bool text,Kind kind,
                float wx=0,float wy=0,float wz=0,bool hasWorld=false){
        const bool extra=kind==Kind::Damage || kind==Kind::Total || kind==Kind::Chatter;
        const bool chatter=kind==Kind::Chatter;
        if(extra && extras>=64)return;
        if(count){
            const auto& p=regions[count-1];
            if(p.x0==x && p.y0==y && p.x1==right && p.y1==bottom &&
               p.text==text && p.extra==extra && p.chatter==chatter &&
               p.hasWorld==hasWorld && (!hasWorld || (p.wx==wx && p.wy==wy && p.wz==wz)))return;
        }
        unsigned index=count;
        if(count==256){
            if(extra || !extras)return;
            // Keep world icons and nameplates even during a damage burst.
            do { --index; } while(index && !regions[index].extra);
            --extras;
        }else ++count;
        regions[index]={x,y,right,bottom,wx,wy,wz,text,extra,chatter,hasWorld};
        if(extra)++extras;
    }
};

// Limit automatic retries for repeated fault bursts. Time spent in the
// driving pause must not count as successful operation.
struct Recovery {
    unsigned bursts=0;
    uint64_t retryAt=0, healthySince=0;
    bool trip(uint64_t now) {
        if(healthySince && now-healthySince>=60000) bursts=0;
        healthySince=0;
        if(++bursts>2) { retryAt=0; return false; }
        retryAt=now+(bursts==1?1500:5000);
        return true;
    }
    bool ready(uint64_t now) const { return retryAt && now>=retryAt; }
    void resumed(uint64_t now) { retryAt=0; healthySince=now; }
};

// True sliding window. Successful callbacks never touch this state.
struct FaultWindow {
    static constexpr unsigned limit=64;
    uint64_t times[limit]{};
    unsigned next=0, count=0;
    bool record(uint64_t now) {
        times[next]=now;
        next=(next+1)%limit;
        if(count<limit) ++count;
        return count==limit && now-times[next]<1000;
    }
};
}
