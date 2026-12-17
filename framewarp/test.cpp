#include "src/fg_lead.h"
#include <cassert>
int main() {
    using r2w::fg_lead_ticks;
    constexpr int hz = 10000000;
    for (int fps=10;fps<=360;++fps) for(int n=2;n<=6;++n) {
        int b=std::min(hz/fps/n,hz/60);
        assert(fg_lead_ticks(b,hz,100,0)==b);
        for(int p=10;p<=100;++p) for(int cap=0;cap<=17;++cap)
            assert(fg_lead_ticks(b,hz,p,cap)==std::min(b*p/100,cap?cap*10000:b));
    }
    assert(fg_lead_ticks(0,hz,100,0)==0);
    assert(fg_lead_ticks(1,hz,10,1)==1);
    assert(fg_lead_ticks(50000,hz,-1,-1)==5000);
    assert(fg_lead_ticks(50000,hz,999,999)==50000);
}
