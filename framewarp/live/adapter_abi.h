#pragma once
#include <stdint.h>

// No pointers, handles, native objects or STL containers in game observations.
// Reticle rules are copied once per generation. Zero shader hashes never match.
typedef struct FWAdapter {
    uint64_t optics[6], translucent[12];
    uint32_t axis, allow_scaled, blend_mask, exact_size;
    uint32_t rig_age_ms, pose_age_ms, prefer_short, strict_hud;
    float depth_scale, nits_scale;
    int32_t extra_dilation;
} FWAdapter;
typedef struct FWCamera {
    uint32_t profile, yaw_only, brake, sampled;
    int64_t event_time, frequency;
    double share, reach, pitch_rad, pitch_deg, window, period, age;
    double samples[2][3], unread[2], scale[2], stick[2], correction[2];
} FWCamera;
typedef struct FWLead {
    double yaw, pitch, decel[2];
    int64_t stamp[2];
} FWLead;
typedef struct FWResources {
    uint32_t width,height,depth_width,depth_height,generated,matched,native_ui;
    float threshold, vfov;
    int32_t dilation;
} FWResources;
typedef struct FWSelection {
    uint32_t allow_reuse, dilation;
    float threshold;
} FWSelection;
typedef struct FWRigRules { uint64_t bones[9], markers[32]; } FWRigRules;
