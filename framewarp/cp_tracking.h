#pragma once
#include <cstdint>

namespace r2w::cp_tracking {
// Caller serializes access with the ink region lock. The usual ink offset
// starts trusted. Keep the learned preference across interruptions, but
// never carry a partial vote into a new sequence of real frames.
struct Offset {
    static constexpr int offsets[4]={-1,0,-2,1};
    int preferred=0, pending=-1;
    unsigned votes=0;
    uint32_t lastFrame=0, lastToken=0;
    bool started=false, used=false;

    void resume() {
        started=used=false;
        pending=-1;
        votes=0;
    }

    int select(uint32_t frame,unsigned available) {
        if(started && frame==lastFrame) return -1;
        if(started && frame!=lastFrame+1u) {
            // Retain the consumed-token floor across short forward gaps.
            if(uint32_t(frame-lastFrame)>4u) resume();
            pending=-1;
            votes=0;
        }
        started=true;
        lastFrame=frame;
        // A disappearing icon must not make us reuse the previous real frame.
        if(used) for(int i=0;i<4;++i)
            if(int32_t(frame+uint32_t(offsets[i])-lastToken)<=0) available&=~(1u<<i);
        if(!(available&(1u<<preferred))) {
            // Ring slots for neighbouring frames routinely coexist. A unique
            // candidate may never appear. Prefer the normal ink alignment, then
            // the current token. Require three advancing matches before switching.
            int candidate=-1;
            for(int i=0;i<4;++i) if(available&(1u<<i)) { candidate=i; break; }
            if(candidate<0) { votes=0; pending=-1; return -1; }
            if(pending!=candidate) { pending=candidate; votes=0; }
            lastToken=frame+uint32_t(offsets[candidate]);
            used=true;
            if(++votes<3) return -1;
            preferred=candidate;
        }
        votes=0;
        pending=-1;
        lastToken=frame+uint32_t(offsets[preferred]);
        used=true;
        return preferred;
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
