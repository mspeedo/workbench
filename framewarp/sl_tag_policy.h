#pragma once
#include <cstdint>

namespace r2w::sl_tag {
// Compatibility only for a missing nested sl::Resource identity. The caller
// separately checks ResourceTag, eTex2d, native D3D12 texture and its extent.
inline bool missing_id(const uint8_t (&guid)[16], uint64_t version, uint32_t type, uint32_t life) {
    if (version > 1 || life > 2 || !(type <= 2 || type == 23 || type == 69)) return false;
    for (auto byte : guid) if (byte) return false;
    return true;
}

enum class UiAction { skip, retain, snapshot };
inline UiAction ui_action(bool enabled, bool indexed, bool until_present, bool in_game, bool list) {
    if (!enabled || !indexed) return UiAction::skip;
    if (until_present) return UiAction::retain;
    return in_game && list ? UiAction::snapshot : UiAction::skip;
}

inline bool full_view(uint64_t width, uint32_t height, const uint32_t* area, uint32_t w, uint32_t h) {
    return w && h && width == w && height == h && !area[0] && !area[1] &&
        (!area[2] || area[2] == w) && (!area[3] || area[3] == h);
}

// Only called after checking the GPU fence. A consumed full-size source can
// be recycled once a later token arrives because the FG group owns its mask.
inline bool consumed(bool full_size, uint64_t read_until, uint32_t incoming, uint32_t stored) {
    const uint32_t advance = incoming - stored;
    return full_size && read_until && advance && advance < 0x80000000u;
}
}
