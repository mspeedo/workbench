#pragma once
#include "identity.h"

namespace fw_live {
// Reuse a validated previous marker only within the same contiguous group.
// Timing owns this copy and clears it on a host, engine or stream reset.
struct Reference {
    int64_t stamp=0,x=0,y=0;
    template<class Lookup>
    bool resolve(const FWHistory& h,const FWObservation& o,int64_t previous,
                 int64_t current,int64_t hz,Lookup lookup) {
        if (previous<=0 || previous>=current || current-previous>hz/10) return false;
        if (stamp==previous && o.slot && h.marker==current && h.frame+1==o.frame &&
            h.slot+1==o.slot && h.token==o.token && h.count==o.count &&
            !((h.flags^o.flags)&(FW_REPORTED|FW_AUTO|FW_S2_MANUAL|FW_S2_DELAY))) return true;
        stamp=0;
        int64_t t=0;
        if (!lookup(o.token-1u,x,y,t) || t!=previous) return false;
        stamp=t;
        return true;
    }
};
}
