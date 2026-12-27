#pragma once
#include "common.h"
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace r2w::remote {
// A single local producer and a single companion. Sequence numbers are
// published last. The companion never supplies a path or a command line.
constexpr unsigned page=4096, lines=4096, stride=512;
struct Channel {
    volatile LONG live, status, request, ack, kind, seconds, span, scope,
        written, result, trace, presents, width, height, flags, format;
    char csv[128], game[192], info[256];
    char reserved[page-640];
    char log[lines][stride];
};
static_assert(offsetof(Channel,log)==page && offsetof(Channel,csv)==64);
inline SRWLOCK lock=SRWLOCK_INIT;
inline Channel* bus=nullptr;
inline std::atomic<bool> active{false};
inline std::atomic<unsigned> duration{0}, frames{0}, scope{0}, format{0};
inline bool broad() { return scope.load(std::memory_order_relaxed)!=0; }
inline void note(const char* line) {
    if (!active.load(std::memory_order_relaxed) || !TryAcquireSRWLockExclusive(&lock)) return;
    if (bus && bus->live) {
        const auto n=unsigned(bus->written);
        std::snprintf(bus->log[n%lines],stride,"%s",line);
        InterlockedIncrement(&bus->written);
    }
    ReleaseSRWLockExclusive(&lock);
}
inline void saved(const wchar_t* name,bool ok) {
    if (!duration.load()) return;
    AcquireSRWLockExclusive(&lock);
    if (bus && bus->live && duration.load() && bus->request!=bus->ack) {
        if (ok) std::snprintf(bus->csv,sizeof(bus->csv),"%ls",name);
        bus->result=ok?1:3;
    }
    ReleaseSRWLockExclusive(&lock);
}
}
