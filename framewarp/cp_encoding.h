#pragma once
#include <cstdint>

namespace r2w {
// One instance per frame resource set. A serial on each slot prevents old
// readbacks from a previous swap chain or discontinuity warming a new cache.
struct CpEncoding {
    uint64_t epoch=0;
    unsigned candidate=255, mode=255, uses=0;

    static constexpr unsigned kVariants = 8;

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
