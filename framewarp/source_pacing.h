#pragma once
#include <atomic>
#include <cstdint>
namespace r2w::sourcepace {
struct Clock {
    uint32_t last=0;
    int64_t release=0;
    int rate=0;
    // Return zero for duplicate or stale tokens. A late release starts a new
    // period instead of borrowing time from the next simulation frame.
    int64_t due(uint32_t token,int fps,int64_t now,int64_t hz) {
        if (fps<30 || fps>120 || hz<=0) return 0;
        const bool current=rate==fps && release>0 && now>=release && now-release<hz/4;
        const uint32_t gap=token-last;
        if (current && (!gap || gap>=0x80000000u)) return 0;
        last=token;
        rate=fps;
        if (!current || gap!=1) return now;
        const auto next=release+(hz+fps/2)/fps;
        return next>now ? next : now;
    }
};
inline std::atomic<int> target{0},state{0},path{0};
inline std::atomic<int64_t> last_tick{0},period_us{0},wait_us{0};
inline std::atomic<bool> recording{false};
bool detected();
void source(uint32_t token,bool native);
void event(const char* type,uint32_t token,int64_t when,double wait=0,const float* forward=nullptr,float yaw=0,float pitch=0);
}
