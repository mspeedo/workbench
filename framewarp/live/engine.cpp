#include "engine.h"
#ifndef FW_COMMIT
#define FW_COMMIT "local"
#endif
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
    out->horizon = [](int64_t,float,int64_t,int64_t now) { return now; };
#endif
    return 1;
}
