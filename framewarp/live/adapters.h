#pragma once
#include "abi.h"
#include "../cp_profile.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace fw_engine {
inline void cyberpunk(FWAdapter& a) {
    using namespace r2w::cp_profile;
    a.optics[0]=sightPS; a.optics[1]=sightDiscardPS;
    a.optics[2]=glassPS; a.optics[3]=glassDiscardPS;
    a.optics[4]=glassBonePS; a.optics[5]=glassBoneDiscardPS;
    a.allow_scaled=1;
}
inline void stalker(FWAdapter& a) {
    a.axis=2;
    a.blend_mask=7; // additive, alpha, transmittance
}
inline void adapter(const char* exe,uint32_t profile,FWAdapter* out) {
    FWAdapter a{};
    a.depth_scale=a.nits_scale=1.f;
    a.rig_age_ms=1500; a.pose_age_ms=250;
    if (profile==FW_CYBERPUNK) cyberpunk(a);
    else if (profile==FW_STALKER) stalker(a);
    // Add exact basename matches here for additional games. Generic capture
    // also requires opt-in and an explicit, nonzero pixel shader allowlist.
    (void)exe;
    *out=a;
}
inline void select_resources(const FWAdapter* a,const FWResources* r,FWSelection* out) {
    out->allow_reuse=!a->strict_hud || r->matched==2;
    out->threshold=r->threshold*a->depth_scale;
    out->dilation=uint32_t(std::clamp(r->dilation+a->extra_dilation,0,6));
}
}
