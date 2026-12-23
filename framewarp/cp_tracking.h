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

// Only compare shape within one animation update. A previous long gun
// may remain cached for idle poses but cannot outrank a newly active pistol.
struct WeaponRank {
    int64_t seen;
    unsigned evidence;
    bool selected;
    float length;
    bool beats(const WeaponRank& other, int64_t window) const {
        if (seen-other.seen > window) return true;
        if (other.seen-seen > window) return false;
        if (evidence != other.evidence) return evidence > other.evidence;
        if (selected != other.selected) return selected;
        return length > other.length;
    }
};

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
