#include "src/fg_lead.h"
#include <cassert>
#include "src/fresh_mouse.h"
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
    using namespace r2w;
    assert(!fresh_marker_valid(0,0,10,1000));
    assert(!fresh_marker_valid(100,101,110,1000));
    assert(!fresh_marker_valid(100,100,99,1000));
    assert(!fresh_marker_valid(100,100,201,1000));
    for (int n=2; n<=6; ++n) for (int i=1; i<=n; ++i) {
        // A 0.01 radian game turn is partially baked into this picture.
        float baked = .01f*i/n, yaw=0, pitch=0;
        FreshMouse ref{100,500,200,.01f-baked,0.f};
        assert(fresh_rotation(ref,110,1000,503,198,.001f,-.001f,yaw,pitch));
        assert(std::fabs(baked+yaw-.013f)<1e-6f && std::fabs(pitch-.002f)<1e-6f);
        assert(fresh_rotation(ref,111,1000,500,200,.001f,-.001f,yaw,pitch));
        assert(std::fabs(baked+yaw-.01f)<1e-6f);
        assert(!fresh_rotation(ref,111,1000,503,198,NAN,-.001f,yaw,pitch));
        assert(!fresh_rotation(ref,210,1000,503,198,.001f,-.001f,yaw,pitch));
    }
}
