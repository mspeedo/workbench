#include "engine.h"
#ifndef FW_COMMIT
#define FW_COMMIT "local"
#endif
// An engine identity must round-trip through the host and mailbox without truncation.
static_assert(sizeof(FW_COMMIT) <= sizeof(FWApi::commit), "commit ID exceeds the engine ABI");
static_assert(std::is_standard_layout_v<FWApi> && std::is_trivially_copyable_v<FWWeapon>);
static_assert(sizeof(FWWeapon)==164 && sizeof(FWBounds)==28, "weapon ABI layout changed");
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif
extern "C" EXPORT int32_t FrameWarpQuery(uint32_t abi, uint32_t bytes, FWApi* out) {
    if (!out || abi != FW_ABI || bytes != sizeof(FWApi)) return 0;
    *out = fw_engine::make_api(FW_COMMIT);
#ifdef FW_TEST_BAD_ABI
    out->abi++;
#elif defined(FW_TEST_BAD_INIT)
    out->lead = nullptr;
#elif defined(FW_TEST_FAILED_PROBE)
    out->lead = [](int64_t,int64_t,int32_t,int32_t)->int64_t { return 1; };
#elif defined(FW_TEST_B)
    out->version = 2;
    out->adapter=[](const char* exe,uint32_t profile,FWAdapter* a) {
        fw_engine::adapter(exe,profile,a);
        a->depth_scale=2;
        a->optics[1]=999;
    };
    out->rig.markers[0]=999;
    out->horizon = [](int64_t,float,int64_t,int64_t now) { return now; };
#endif
    return 1;
}
