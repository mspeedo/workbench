// Exercise the DLL through an actual C caller, independently of host headers.
#include "abi.h"
#include <assert.h>
#include <string.h>
int32_t FrameWarpQuery(uint32_t,uint32_t,FWApi*);
int main(void) {
    FWApi a={0};
    assert(!FrameWarpQuery(FW_ABI-1,sizeof(a),&a));
    assert(!FrameWarpQuery(FW_ABI,sizeof(a)-1,&a));
    assert(!FrameWarpQuery(FW_ABI,sizeof(a),0));
    assert(FrameWarpQuery(FW_ABI,sizeof(a),&a));
    assert(a.bytes==sizeof(a) && a.pan_bytes==sizeof(FWPanSample));
    assert(a.mouse_bytes==sizeof(FWFreshMouse) && a.pacer_bytes==sizeof(FWBurstPacer));
    assert(a.hud(1,1,0) && !a.hud(0,.8f,.2f) && a.hud(0,.2f,.2f));
    float strength=0;
    uint32_t pixels=0;
    a.blit(3440,1440,3,.5f,1,&strength,&pixels);
    assert(strength==2 && pixels==2476800);
    assert(a.overrun_ms(16000,15000,1000000)==1);
    FWWeapon w={0};
    FWBounds box={0};
    w.vfov=1;
    w.aspect=2;
    w.max_limit=2;
    a.weapon(&w,&box);
    assert(box.empty && box.zmax==0);
    w.pts[1].y=1;
    w.has_pt[1]=1;
    a.weapon(&w,&box);
    assert(!box.empty && box.u0<.5f && box.u1>.5f && box.zmax>1.18f && box.zmax<1.20f);
    return 0;
}
