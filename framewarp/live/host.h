#pragma once
#include "engine.h"
#include "filters.h"
#include "diagnostics.h"
#include "verify.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <utility>

// One host, even when included from both main.cpp and warp.cpp.
// Only the worker touches module handles and paths. No loader calls under gate.
namespace fw_live {
struct Image {
    FWApi api{};
    HMODULE module{};
    wchar_t file[MAX_PATH]{};
};
inline Image active{fw_engine::make_api("built-in")}, previous{};
inline SRWLOCK gate = SRWLOCK_INIT;
inline uint64_t engine_generation=1; // protected by gate
inline thread_local bool reading = false;

// Nested game_view calls inside one in-band submission use one generation.
// Standalone camera and presenter callbacks acquire independent leases.
class Lease {
    // All leases are stack-scoped. Nested calls borrow their caller's
    // generation without writing thread-local state or touching the lock.
    const bool owner=!reading;
public:
    Lease() {
        if (owner) { AcquireSRWLockShared(&gate); reading=true; }
    }
    ~Lease() {
        if (owner) { reading=false; ReleaseSRWLockShared(&gate); }
    }
    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    const FWApi* operator->() const { return &active.api; }
};

inline void forecast(const FWCamera& c,r2w::braking::Axis& x,r2w::braking::Axis& y,double& yaw,double& pitch) {
    FWLead p{0,0,{x.brake,y.brake},{x.stamp,y.stamp}};
    Lease engine;
    const auto session=brake_trace.session.load(std::memory_order_relaxed);
    engine->predict(&c,&p);
    const auto valid=[](double v) { return std::isfinite(v) && std::abs(v)<=.51; };
    if (!valid(p.yaw) || !valid(p.pitch) || !(p.decel[0]>=0) || !(p.decel[1]>=0) ||
        !std::isfinite(p.decel[0]) || !std::isfinite(p.decel[1])) {
        yaw=pitch=0;
        x=y={};
        return;
    }
    if (session && c.sampled) brake_trace.sample(session,*engine.operator->(),c,p);
    x={p.decel[0],p.stamp[0]}; y={p.decel[1],p.stamp[1]};
    yaw=p.yaw;
    pitch=c.yaw_only ? 0 : p.pitch;
}

inline bool compatible(const FWApi& a) {
    return a.abi == FW_ABI && a.bytes == sizeof(a) && a.version && a.commit[0] &&
        std::memchr(a.commit,0,sizeof(a.commit)) && a.mouse_bytes == sizeof(FWFreshMouse) &&
        a.pan_bytes == sizeof(FWPanSample) && a.pacer_bytes == sizeof(FWBurstPacer) &&
        a.lead && a.horizon && a.pace && a.rotate && a.interpolate && a.smooth && a.limit && a.turn_scale &&
        a.adapter && a.predict && a.resources && a.sight_body && a.pack_body &&
        a.identify && a.step && a.weapon && a.hud && a.blit && a.overrun_ms;
}

inline bool probe(const FWApi& a) {
    if (!*a.sight_body || !*a.pack_body || std::strlen(a.sight_body)>15000 ||
        std::strlen(a.pack_body)>15000) return false;
    for (uint32_t id:{FW_GENERIC,FW_STALKER,FW_CYBERPUNK}) {
        FWAdapter r{};
        a.adapter("",id,&r);
        if (!fw_rules::valid(r)) return false;
        FWCamera c{};
        c.profile=id;
        FWLead lead{};
        a.predict(&c,&lead);
        if (lead.yaw || lead.pitch) return false;
    }
    FWHistory history{};
    FWObservation obs{1,1,1,0,4,FW_INDEXED|FW_REPORTED};
    FWDecision decision{};
    a.step(&history,&obs,&decision);
    if (decision.source!=2 || decision.group!=1 || decision.original) return false;
    FWFreshMouse m{100};
    float yaw=0, pitch=0;
    FWBurstPacer b{};
    FWPanSample p{}, old{};
    if (a.lead(0,10000,100,0) || a.pace(&b,1,0,4,100,10,10000) ||
        !a.rotate(&m,100,10000,0,0,1,1,&yaw,&pitch) || yaw || pitch ||
        !a.interpolate(&m,100,10000,0,0,1,1,&yaw,&pitch) || yaw || pitch ||
        a.smooth(&p,&old,0,0,100,10,10000,0,0,1,20,&m,1,1) ||
        a.horizon(0,1,10,100)!=100 || a.turn_scale(0,1,1,0,0)!=1) return false;
    a.limit(&yaw,&pitch,1,1,.8f);
    return yaw==0 && pitch==0;
}

enum class Result { idle, loading, loaded, restored, no_previous, copy_failed, load_failed,
                    mismatch, failed_probe, cancelled, verification, worker_failed };
inline std::atomic<Result> status{Result::idle};
inline std::atomic<bool> busy{false};
inline bool rollback=false;
inline unsigned long long serial=0;
inline const char* message(Result r) {
    switch (r) {
    case Result::verification: return "DLL digest or commit mismatch. Current engine retained.";
    case Result::cancelled: return "Remote permission withdrawn. Current engine retained.";
    case Result::idle: return "Built-in production algorithms";
    case Result::loading: return "Preparing engine...";
    case Result::loaded: return "Engine validated and active";
    case Result::restored: return "Previous engine restored";
    case Result::no_previous: return "No previous engine";
    case Result::copy_failed: return "Check FrameWarpEngine.dll and folder write access. Current engine retained.";
    case Result::load_failed: return "DLL load failed. Check x64 build and dependencies. Current engine retained.";
    case Result::mismatch: return "Incompatible engine. Use matching DLL or restart with matching host.";
    case Result::failed_probe: return "Engine self-test failed. Current engine retained.";
    default: return "Could not start reload worker";
    }
}

inline void discard(Image& image) {
    if (image.module) FreeLibrary(image.module);
    if (*image.file) DeleteFileW(image.file);
    image = {};
}

// Serial worker only. Both old slots remain intact until the candidate passes.
inline Result replace(HMODULE host, bool restore, const Update* update=nullptr) {
    if (!authorized(update)) return Result::cancelled;
    Image next{};
    if (restore) {
        if (!previous.api.version) return Result::no_previous;
    } else {
        wchar_t dir[MAX_PATH]{}, source[MAX_PATH]{};
        DWORD n = GetModuleFileNameW(host,dir,MAX_PATH);
        if (!n || n>=MAX_PATH) return Result::copy_failed;
        auto slash = std::wcsrchr(dir,L'\\');
        if (!slash || (slash-dir) + 84 >= MAX_PATH) return Result::copy_failed;
        slash[1]=0;
        if (swprintf_s(source,L"%lsFrameWarpEngine.dll",dir)<0 ||
            swprintf_s(next.file,L"%lsFrameWarpEngine.%lu.%llu.%llu.dll",dir,
                GetCurrentProcessId(),GetTickCount64(),++serial)<0) return Result::copy_failed;
        LockedImage lock;
        if (update) {
            if (!lock.stage(next.file,*update)) return Result::verification;
            if (!authorized(update)) {
                lock.close();
                discard(next);
                return Result::cancelled;
            }
        } else if (!CopyFileW(source,next.file,TRUE)) return Result::copy_failed;
        next.module=LoadLibraryExW(next.file,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        lock.close();
        if (!next.module) { discard(next); return Result::load_failed; }
        auto query=reinterpret_cast<FWQuery>(GetProcAddress(next.module,"FrameWarpQuery"));
        if (!query || !query(FW_ABI,sizeof(FWApi),&next.api) || !compatible(next.api)) {
            discard(next);
            return Result::mismatch;
        }
        if (update && std::strcmp(next.api.commit,update->commit)) {
            discard(next);
            return Result::verification;
        }
        if (!probe(next.api)) { discard(next); return Result::failed_probe; }
    }

    // Drain all engine call sites. Holding the lock only for POD swaps avoids
    // loader lock inversion. No DLL address is referenced by a GPU command.
    // Never queue a writer behind a submission that may be waiting on a
    // different thread entering a camera callback. Retry only on the worker.
    while (!TryAcquireSRWLockExclusive(&gate)) {
        if (!authorized(update)) { discard(next); return Result::cancelled; }
        Sleep(1);
    }
    if (!authorized(update)) {
        ReleaseSRWLockExclusive(&gate);
        discard(next);
        return Result::cancelled;
    }
    if (!restore) std::swap(previous,next);
    std::swap(active,previous);
    ++engine_generation;
    ReleaseSRWLockExclusive(&gate);
    discard(next);
    return restore ? Result::restored : Result::loaded;
}

inline DWORD WINAPI worker(void* param) {
    HMODULE host = static_cast<HMODULE>(param);
    status.store(replace(host,rollback));
    busy.store(false);
    FreeLibraryAndExitThread(host,0);
}

inline bool request(bool restore) {
    if (busy.exchange(true)) return false;
    status.store(Result::loading);
    rollback=restore;
    HMODULE host=nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&gate),&host)) {
        HANDLE thread=CreateThread(nullptr,0,worker,host,0,nullptr);
        if (thread) { CloseHandle(thread); return true; }
        FreeLibrary(host);
    }
    status.store(Result::worker_failed);
    busy.store(false);
    return false;
}
}
