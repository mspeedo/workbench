#pragma once
#include "identity.h"
#include <cstring>

namespace fw_engine {
// The host supplies a lower-case executable basename. No paths or native
// game objects enter the engine. Profiles only select camera timing policy.
struct Profile {
    const char* executable;
    uint32_t id, minimum;
    float max_error, separation;
};
inline constexpr Profile profiles[] = {
    {"cyberpunk2077.exe", FW_CYBERPUNK, 32, .16f, .22f},
    {"stalker2-win64-shipping.exe", FW_STALKER, 24, .20f, .25f},
    {"stalker2-wingdk-shipping.exe", FW_STALKER, 24, .20f, .25f},
    {"stalker2.exe", FW_STALKER, 24, .20f, .25f}
};
inline constexpr Profile generic{"", FW_GENERIC, 32, .16f, .22f};
inline uint32_t identify(const char* exe) {
    for (const auto& p:profiles) if (!std::strcmp(p.executable,exe)) return p.id;
    return FW_GENERIC;
}
inline const Profile& policy(uint32_t id) {
    for (const auto& p:profiles) if (p.id==id) return p;
    return generic;
}
}
