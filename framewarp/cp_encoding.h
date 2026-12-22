#pragma once
#include <cstdint>

namespace r2w {
// One instance per frame resource set. A serial on each slot prevents old
// readbacks from a previous swap chain or discontinuity warming a new cache.
struct CpEncoding {
    uint64_t epoch=0;
    unsigned candidate=255, mode=255, uses=0;

    static constexpr unsigned kVariants = 8;
    static constexpr bool directPQ(bool cyberpunk, bool enhancements, bool hdr10) {
        return cyberpunk && enhancements && hdr10;
    }

    static constexpr bool fullscreenScope(bool direct, bool reticle, bool indexed,
                                          int match, float vfov) {
        return direct && reticle && indexed && match==2 && vfov>.05f && vfov<.35f;
    }
    // A real scope snapshot can cover the entire screen after HUD dilation.
    // Its exemption expires at the end of the associated MFG burst.
    static constexpr bool scopeCoverage(bool scoped, uint32_t source, uint32_t mask,
                                        uint32_t color, uint32_t present, bool generated) {
        return scoped && mask==source && color==source && present==source+uint32_t(generated);
    }

    unsigned begin(uint64_t serial, bool continuous) {
        if (!continuous || !epoch || uses>=60) {
            *this=CpEncoding{};
            epoch=serial;
        }
        if (mode<kVariants) ++uses;
        return mode;
    }
    void observe(uint64_t source, unsigned result, bool within) {
        if (!epoch || epoch!=source) return;
        // 256 marks an ambiguous probe (e.g. a black loading screen).
        // 512 denotes a cached frame, with coverage but no mode readback.
        if (!within || (result>=kVariants && result!=512)) {
            *this=CpEncoding{};
        } else if (result<kVariants) {
            if (candidate==result) mode=result;
            else { candidate=result; mode=255; }
        }
    }
};
}
