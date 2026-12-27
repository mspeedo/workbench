#pragma once
#include <cwchar>
#include <cstdint>

namespace r2w::stalker2 {
inline bool matches(const wchar_t* name) {
    return !_wcsicmp(name, L"Stalker2-Win64-Shipping.exe") ||
           !_wcsicmp(name, L"Stalker2-WinGDK-Shipping.exe");
}

inline bool full_view(uint64_t width, uint32_t height, const uint32_t* area,
                      uint32_t screen_w, uint32_t screen_h) {
    return screen_w && screen_h && width == screen_w && height == screen_h &&
           !area[0] && !area[1] && (!area[2] || area[2] == width) &&
           (!area[3] || area[3] == height);
}
}
