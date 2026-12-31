#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>

// Keep disk I/O outside the measured frames. Writers never wait for another
// render worker. Retain the first messages and account for overflow.
namespace fw_capture {
struct LogBuffer {
    struct Line { int64_t tick; int level; char text[1024]; };
    static constexpr unsigned capacity=512;
    std::atomic<bool> enabled{false};
    std::atomic<uint64_t> session{0};
    std::atomic<unsigned> dropped{0};
    std::mutex guard;
    Line lines[capacity]{};
    unsigned count=0;
    int64_t origin=0;
    bool active() const { return enabled.load(std::memory_order_relaxed); }
    void begin(int64_t start) {
        std::lock_guard<std::mutex> lock(guard);
        origin=start;
        ++session;
        count=0;
        dropped=0;
        enabled.store(true,std::memory_order_release);
    }
    void append(int64_t tick,int level,const char* text) {
        if (!active() || !text) return;
        std::unique_lock<std::mutex> lock(guard,std::try_to_lock);
        if (!lock) { ++dropped; return; }
        if (!active() || tick<origin) return;
        if (count==capacity) { ++dropped; return; }
        auto& line=lines[count++];
        line.tick=tick;
        line.level=level;
        std::snprintf(line.text,sizeof(line.text),"%s",text);
    }
    void stop() { enabled.store(false,std::memory_order_release); }
    bool write(FILE* file,int64_t hz) {
        if (!file || hz<=0) return false;
        std::lock_guard<std::mutex> lock(guard);
        std::fprintf(file,"FrameWarp diagnostic session | %u messages | %u dropped\n",count,dropped.load());
        for (unsigned i=0;i<count;++i) {
            const auto& line=lines[i];
            std::fprintf(file,"%12.3f ms [%d] %s\n",double(line.tick-origin)*1000.0/hz,line.level,line.text);
        }
        return !std::ferror(file);
    }
};
inline LogBuffer messages;
inline bool active() { return messages.active(); }
}
