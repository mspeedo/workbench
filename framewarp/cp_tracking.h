#pragma once
#include <cstdint>

namespace r2w::cp_tracking {
// Caller serializes access with the ink region lock. The usual ink offset
// starts trusted. Switch only on consecutive, unambiguous real frames.
struct Offset {
    static constexpr int offsets[4]={-1,0,-2,1};
    int preferred=0, pending=-1;
    unsigned votes=0;
    uint32_t lastFrame=0, lastToken=0;
    bool started=false, used=false;

    int select(uint32_t frame,unsigned available) {
        if(started && frame==lastFrame) return -1;
        if(started && frame!=lastFrame+1u) *this=Offset{};
        started=true;
        lastFrame=frame;
        // A disappearing icon must not make us reuse the previous real frame.
        if(used) for(int i=0;i<4;++i)
            if(int32_t(frame+uint32_t(offsets[i])-lastToken)<=0) available&=~(1u<<i);
        if(!(available&(1u<<preferred))) {
            int only=-1;
            for(int i=0;i<4;++i) if(available==(1u<<i)) only=i;
            if(only<0) { votes=0; pending=-1; return -1; }
            if(pending!=only) { pending=only; votes=0; }
            // A rejected candidate also ages out. Otherwise the preceding frame's
            // offset 0 can masquerade as a good -1 on the very next frame.
            lastToken=frame+uint32_t(offsets[only]);
            used=true;
            if(++votes<3) return -1;
            preferred=only;
        }
        votes=0;
        pending=-1;
        lastToken=frame+uint32_t(offsets[preferred]);
        used=true;
        return preferred;
    }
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
