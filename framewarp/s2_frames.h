#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>

namespace r2w::s2frames {
// Ticket zero means keep the game's original draw. One serial space for
// indexed and fallback frames prevents collisions on mode changes.
class Owners {
    enum class Mode { idle, indexed, fallback };
    struct Entry { uint32_t index=0, ticket=0; };
    Entry history[16]{};
    Mode mode=Mode::idle;
    std::mutex guard;
    uint32_t serial=0, latest=0, fallback=0;
    bool seen=false;
    std::atomic<uint32_t> recording{0};
    uint32_t next() { if (++serial==0) ++serial; return serial; }
    void change(Mode m) {
        recording.store(0,std::memory_order_release);
        for (auto& entry:history) entry={};
        mode=m; seen=false; fallback=0;
    }
public:
    std::atomic<bool> enabled{false};
    void enable(bool on) {
        std::lock_guard<std::mutex> l(guard);
        change(Mode::idle);
        enabled.store(on,std::memory_order_release);
    }
    void reset() {
        std::lock_guard<std::mutex> l(guard);
        change(Mode::idle);
    }
    uint32_t capture() const { return recording.load(std::memory_order_acquire); }
    bool owns(uint32_t ticket) const { return ticket && ticket==capture(); }
    void begin(uint32_t index) {
        if (!enabled.load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> l(guard);
        if (mode!=Mode::indexed || (seen && int32_t(index-latest)<=0)) return;
        seen=true; latest=index;
        const auto ticket=next();
        history[index%16]={index,ticket};
        recording.store(ticket,std::memory_order_release);
    }
    // Called after MFG group reconciliation. Never advance the fallback
    // on an unidentified generated picture or guess from a layer's age.
    void present(bool indexed,bool fg,uint32_t index) {
        if (!enabled.load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> l(guard);
        const Mode m=indexed ? Mode::indexed : (fg ? Mode::idle : Mode::fallback);
        if (mode!=m) change(m);
        if (m==Mode::fallback) {
            fallback=recording.exchange(next(),std::memory_order_acq_rel);
        } else if (m==Mode::indexed && (!seen || int32_t(index-latest)>=0)) {
            latest=index; seen=true;
            recording.store(0,std::memory_order_release);
        }
    }
    uint32_t lookup(bool indexed,uint32_t index) {
        std::lock_guard<std::mutex> l(guard);
        if (!indexed) return mode==Mode::fallback ? fallback : 0;
        const auto& entry=history[index%16];
        return mode==Mode::indexed && entry.index==index ? entry.ticket : 0;
    }
};

// Target metadata can be resolved lazily, but ownership belongs to the bind.
// Only a matching target pins the command list until Reset.
struct Recording {
    uint32_t bound=0, owner=0;
    void bind(const Owners& frames) { bound=frames.capture(); }
    uint32_t matched(const Owners& frames) {
        if (!owner) owner=bound;
        return owner==bound && frames.owns(owner) ? owner : 0;
    }
};
}
