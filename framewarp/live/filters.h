#pragma once
#include "abi.h"
#include <cmath>

namespace fw_rules {
inline bool valid(const FWAdapter& a) {
    return a.axis<=2 && a.allow_scaled<=1 && a.blend_mask<=7 && a.exact_size<=1 &&
        a.rig_age_ms<=2000 && a.pose_age_ms<=500 && a.prefer_short<=1 && a.strict_hud<=1 &&
        a.depth_scale>0 && a.depth_scale<=4 && a.nits_scale>=0 && a.nits_scale<=4 &&
        a.extra_dilation>=-6 && a.extra_dilation<=6;
}
inline unsigned optic(const FWAdapter& rules,uint64_t hash) {
    if (hash) for (unsigned i=0;i<6;++i) if (rules.optics[i]==hash) return i;
    return 6;
}
inline bool translucent(const FWAdapter& rules,uint64_t hash,unsigned blend,bool generic) {
    if (!(rules.blend_mask&blend)) return false;
    bool any=false;
    for (auto h:rules.translucent) if (h) {
        any=true;
        if (h==hash) return true;
    }
    return !generic && !any;
}
inline bool has_hashes(const FWAdapter& rules) {
    for (auto h:rules.translucent) if (h) return true;
    return false;
}
inline bool prefer(const FWAdapter& a,double age,float length,bool found,float best) {
    return age>=0 && age<=a.rig_age_ms && (!found || (a.prefer_short ? length<best : length>best));
}
}
