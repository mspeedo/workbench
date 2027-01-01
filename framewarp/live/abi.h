#pragma once
#include <stdint.h>

// Windows x64, default calling convention. All records borrowed for one call.
// Increment FW_ABI on any change to layout, semantics or function signatures.
#define FW_ABI 4u
#ifdef __cplusplus
#define FW_INIT(x) = x
extern "C" {
#else
#define FW_INIT(x)
#endif
#pragma pack(push, 8)
#include "identity.h"
#include "adapter_abi.h"
typedef struct FWFreshMouse {
    int64_t marker FW_INIT(0), x FW_INIT(0), y FW_INIT(0);
    float to_marker_yaw FW_INIT(0), to_marker_pitch FW_INIT(0);
    float group_yaw FW_INIT(0), group_pitch FW_INIT(0);
    uint8_t has_group_delta FW_INIT(0);
    float max_bias_y FW_INIT(0.015f);
    int64_t pitch_marker FW_INIT(0), yaw_marker FW_INIT(0);
} FWFreshMouse;
typedef struct FWPanSample {
    int64_t time FW_INIT(0), x FW_INIT(0), y FW_INIT(0), marker FW_INIT(0);
    uint32_t place FW_INIT(0);
    float remaining_yaw FW_INIT(0), remaining_pitch FW_INIT(0);
    float step_x FW_INIT(0), step_y FW_INIT(0);
    float raw_x FW_INIT(0), raw_y FW_INIT(0);
    // Causal virtual aim clock and continuous marker-bias state.
    int64_t aim_time FW_INIT(0);
    double period_ema FW_INIT(0.0);
    double group_min_slack FW_INIT(0.0);
    double slack_pull FW_INIT(0.0);
    int64_t marker_x FW_INIT(0), marker_y FW_INIT(0);
    float bias_x FW_INIT(0.f), bias_y FW_INIT(0.f);
    uint8_t clock_valid FW_INIT(0);
    float released_x FW_INIT(0), released_y FW_INIT(0);
    int64_t pitch_marker FW_INIT(0), yaw_marker FW_INIT(0);
} FWPanSample;
typedef struct FWBurstPacer {
    uint32_t group_index FW_INIT(0);
    int64_t group_start FW_INIT(0);
    int64_t last_submit FW_INIT(0);
    double period_ema FW_INIT(0.0);
    uint32_t last_place FW_INIT(0);
    uint32_t last_size FW_INIT(0);
    uint32_t cooldown FW_INIT(0);
    uint32_t clean_streak FW_INIT(100);
    uint8_t active FW_INIT(0);
} FWBurstPacer;
#undef FW_INIT
typedef struct FWVec3 { float x,y,z; } FWVec3;
typedef struct FWQuat { float x,y,z,w; } FWQuat;
typedef struct FWWeapon {
    FWVec3 cam, pts[7], bmin, bmax;
    FWQuat r_weap_rot;
    uint8_t has_pt[7], has_rig;
    float length, vfov, aspect, pitch, max_limit;
} FWWeapon;
typedef struct FWBounds {
    float u0,v0,u1,v1,zmax,length;
    uint32_t empty;
} FWBounds;
typedef struct FWApi {
    uint32_t abi, bytes, mouse_bytes, pan_bytes, pacer_bytes, version;
    char commit[41];
    int64_t (*lead)(int64_t, int64_t, int32_t, int32_t);
    int64_t (*horizon)(int64_t, float, int64_t, int64_t);
    int64_t (*pace)(FWBurstPacer*, uint32_t, uint32_t, uint32_t, int64_t, int64_t, int64_t);
    int32_t (*rotate)(const FWFreshMouse*, int64_t, int64_t, int64_t, int64_t, float, float, float*, float*);
    int32_t (*interpolate)(const FWFreshMouse*, int64_t, int64_t, double, double, float, float, float*, float*);
    int32_t (*smooth)(FWPanSample*, const FWPanSample*, uint32_t, uint32_t, int64_t, int64_t,
                      int64_t, uint32_t, uint32_t, double, int32_t, const FWFreshMouse*, float, float);
    void (*limit)(float*, float*, float, float, float);
    float (*turn_scale)(float, float, float, float, float);
    void (*weapon)(const FWWeapon*, FWBounds*);
    uint32_t (*hud)(uint32_t, float, float);
    void (*blit)(uint32_t, uint32_t, float, float, uint32_t, float*, uint32_t*);
    double (*overrun_ms)(int64_t, int64_t, int64_t);
    uint32_t (*identify)(const char*);
    void (*step)(FWHistory*,const FWObservation*,FWDecision*);
    void (*adapter)(const char*,uint32_t,FWAdapter*);
    void (*predict)(const FWCamera*,FWLead*);
    void (*resources)(const FWAdapter*,const FWResources*,FWSelection*);
    const char* sight_body;
    const char* pack_body;
    FWRigRules rig;
} FWApi;
typedef int32_t (*FWQuery)(uint32_t, uint32_t, FWApi*);
#pragma pack(pop)
#ifdef __cplusplus
}
#endif
