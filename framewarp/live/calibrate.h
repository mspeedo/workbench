#pragma once
#include "profiles.h"
#include <algorithm>
#include <cmath>

namespace fw_engine {
// Zoom and other camera motion can make both estimates poor. Keep the
// learned delay until the alternative wins with the same confidence.
constexpr uint32_t select_delay(const Profile& p, uint32_t delayed, float error_now, float error_old) {
    const float candidate=delayed ? error_now : error_old;
    const float current=delayed ? error_old : error_now;
    return candidate<p.max_error && candidate<p.separation*current ? 1u-delayed : delayed;
}

static_assert(select_delay(generic,1,.598f,.301f)==1); // Both estimates poor during zoom.
static_assert(select_delay(generic,1,.08f,.09f)==1);   // Too close to distinguish.
static_assert(select_delay(generic,1,.01f,.60f)==0);
static_assert(select_delay(generic,0,.60f,.01f)==1);

// Compare camera displacement against two hypotheses in radians. Constant
// speed and quiet axes contain no timing information. Bound any single vote.
inline void observe_axis(FWAxis& a, const Profile& p, float input, float camera, bool adjacent) {
    if (!std::isfinite(input) || !std::isfinite(camera) ||
        std::abs(input)>.35f || std::abs(camera)>.35f) { a={}; return; }
    const float prior=a.last;
    a.last=input;
    if (!adjacent) return;
    const float scale=std::max(std::abs(input),std::abs(prior));
    if (scale<.0005f || std::abs(input-prior)<.35f*scale) return;
    auto error=[&](float estimate) {
        const float e=(camera-estimate)/scale;
        return std::min(e*e,1.f);
    };
    const float gain=1.f/float(std::min(++a.votes,32u));
    a.error_now+=gain*(error(input)-a.error_now);
    a.error_old+=gain*(error(prior)-a.error_old);
    if (a.votes<p.minimum) return;
    a.delayed=select_delay(p,a.delayed,a.error_now,a.error_old);
}

// A token alone can repeat across swapchains, pauses and 32-bit wrap.
// A group starts at slot zero and cannot change size or source in flight.
inline void step(FWHistory* state,const FWObservation* obs,FWDecision* result) {
    auto& h=*state;
    const auto& o=*obs;
    auto& d=*result;
    d={};
    const bool reference=(o.flags&FW_REFERENCE) && o.marker>0 && o.previous>0 && o.previous<o.marker;
    // Manual S2 compensation remains independent of calibration availability.
    if (reference && (o.flags&FW_S2_DELAY)) d.applied=2;
    if (!(o.flags&FW_INDEXED) || o.count<2 || o.count>8 || o.slot>=o.count) {
        h={}; return;
    }
    const bool continuous=h.count && h.stream==o.stream && h.frame+1==o.frame &&
        h.profile==o.profile && !((h.flags^o.flags)&(FW_AUTO|FW_S2_MANUAL|FW_S2_DELAY));
    if (!o.slot) {
        const bool adjacent=continuous && h.slot+1==h.count && h.token+1==o.token;
        if (!adjacent || (reference && h.marker && h.marker!=o.previous)) h={};
        const bool motion=reference && (o.flags&FW_MOTION);
        if (motion) {
            for (unsigned i=0;i<2;++i)
                observe_axis(h.axis[i],policy(o.profile),o.input[i],o.camera[i],h.motion!=0);
        }
        h.motion=motion;
        h.marker=reference ? o.marker : 0;
        h.group=o.frame;
        h.token=o.token;
        h.count=o.count;
        h.flags=o.flags;
        h.profile=o.profile;
        h.stream=o.stream;
    } else if (!continuous || h.slot+1!=o.slot || o.token!=h.token || h.count!=o.count ||
               ((h.flags^o.flags)&FW_REPORTED) || (reference && h.marker && h.marker!=o.marker)) {
        h={}; return;
    }
    h.frame=o.frame;
    h.slot=o.slot;
    d.group=h.group;
    d.source=(o.flags&FW_REPORTED) ? 2 : 1;
    d.original=(o.slot+1==o.count);
    d.learned=h.axis[0].delayed | (h.axis[1].delayed<<1);
    if (reference && h.marker==o.marker && (o.flags&FW_AUTO))
        d.applied |= d.learned & ((o.flags&FW_S2_MANUAL) ? 1u : 3u);
}
}
