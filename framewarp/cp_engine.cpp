// Cyberpunk 2077 engine-level integration.
// Engine byte patterns, REDengine camera offsets, and native 2.51 camera tracker
// adapted from chasmlol/reflex2-framewarp-reshade (MIT License).
#include "cp_engine.h"
#include "cp_engine_math.h"
#include "camera.h"
#include "common.h"
#include "cp_engine_probe.h"
#include "hooks.h"
#include "input_client.h"
#include "settings.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

namespace r2w::cp_engine {

namespace {

using namespace cp_math;

// ----------------------------------------------------------------------------------------------------
// Process guard
// ----------------------------------------------------------------------------------------------------

bool check_cyberpunk_exe() {
    wchar_t path[MAX_PATH * 2]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return false;
    const wchar_t* base = std::wcsrchr(path, L'\\');
    const wchar_t* slash = std::wcsrchr(path, L'/');
    if (slash && (!base || slash > base)) base = slash;
    const wchar_t* name = base ? base + 1 : path;
    return _wcsicmp(name, L"Cyberpunk2077.exe") == 0;
}

// ----------------------------------------------------------------------------------------------------
// Executable code scanner
// ----------------------------------------------------------------------------------------------------

uint8_t* find_code_pattern(const uint8_t* first, size_t first_len,
                           size_t wild_len, const uint8_t* after, size_t after_len, int& found) {
    found = 0;
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return nullptr;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const size_t total = first_len + wild_len + after_len;
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* target = nullptr;
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0 || sec->Misc.VirtualSize < total) continue;
        uint8_t* const begin = base + sec->VirtualAddress;
        uint8_t* const end = begin + sec->Misc.VirtualSize - total;
        for (uint8_t* at = begin; at <= end; ++at) {
            at = static_cast<uint8_t*>(std::memchr(at, first[0], size_t(end - at) + 1));
            if (!at) break;
            if (std::memcmp(at, first, first_len) == 0 &&
                (after_len == 0 || std::memcmp(at + first_len + wild_len, after, after_len) == 0)) {
                target = at;
                ++found;
            }
        }
    }
    return target;
}

uint64_t now_us() { return uint64_t(std::max(0.0, qpc_ms(qpc_now()) * 1000.0)); }

// ----------------------------------------------------------------------------------------------------
// Native 2.51 camera mode tracker (vtable hooks + vehicle_solve MinHook)
// ----------------------------------------------------------------------------------------------------

struct NativeStage {
    uintptr_t id = 0;
    uint64_t us = 0;
    Vec3 pivot = {};
    double distance = 0.0;
};

using NativeGetter = uintptr_t (*)(uint8_t*, uint8_t*);

std::mutex g_native_lock;
CamMatcher g_matcher;
NativeStage g_stages[2]{};
NativeGetter g_foot_matrix = nullptr;
NativeGetter g_vehicle_solve = nullptr;
NativeGetter g_native_orig[4]{};
std::atomic<bool> g_native_ready{false};
std::atomic<CamMode> g_active_mode{CamFirst};

struct PatchedVtableSlot {
    void** slot = nullptr;
    void* original = nullptr;
};
PatchedVtableSlot g_vtable_slots[5]{};
int g_vtable_slot_count = 0;

Vec3 read_fixed_pos(const uint8_t* where) {
    int32_t p[3];
    std::memcpy(p, where, sizeof(p));
    return {double(p[0]) / 131072.0, double(p[1]) / 131072.0, double(p[2]) / 131072.0};
}

Vec3 read_float3(const uint8_t* where) {
    float v[3];
    std::memcpy(v, where, sizeof(v));
    return vec3(v);
}

uintptr_t hk_foot_matrix(uint8_t* obj, uint8_t* out) {
    const uintptr_t res = g_foot_matrix(obj, out);
    if (!g_native_ready.load(std::memory_order_relaxed) || !g_settings.cp_hud) return res;
    std::lock_guard<std::mutex> lock(g_native_lock);
    g_stages[0] = {uintptr_t(obj), now_us(), read_float3(out + 48), 0.0};
    return res;
}

uintptr_t hk_vehicle_solve(uint8_t* obj, uint8_t* args) {
    const Vec3 anchor = read_float3(args + 0x30);
    const uintptr_t res = g_vehicle_solve(obj, args);
    if (!g_native_ready.load(std::memory_order_relaxed) || !g_settings.cp_hud) return res;
    float length = 0.0f;
    std::memcpy(&length, obj + 0x4d4, 4);
    std::lock_guard<std::mutex> lock(g_native_lock);
    g_stages[1] = {uintptr_t(obj), now_us(), anchor, double(length)};
    return res;
}

template <CamMode mode>
uintptr_t hk_read_pose(uint8_t* iface, uint8_t* out) {
    const uintptr_t res = g_native_orig[mode](iface, out);
    if (!g_native_ready.load(std::memory_order_relaxed) || !g_settings.cp_hud) return res;
    const uintptr_t identity = uintptr_t(iface) - 0x120;
    float q[4];
    std::memcpy(q, out + 16, sizeof(q));
    const double rot[4] = {q[0], q[1], q[2], q[3]};
    const Axes axes = axes_from_quat(rot);
    const Vec3 eye = read_fixed_pos(out);
    CamPose pose{mode, identity};
    std::lock_guard<std::mutex> lock(g_native_lock);
    const uint64_t t = now_us();
    if constexpr (mode == CamFoot || mode == CamDrive) {
        const NativeStage& s = g_stages[mode == CamFoot ? 0 : 1];
        if (s.id == identity && t >= s.us && t - s.us <= 100000) {
            if constexpr (mode == CamDrive) {
                pose.arm = local(axes, sub(eye, s.pivot));
                pose.valid = std::fabs(norm(pose.arm) - s.distance) <= 0.003;
            } else {
                const Axes basis{read_float3(iface + 0x280), read_float3(iface + 0x2a0), read_float3(iface + 0x290)};
                const Vec3 relative = sub(read_float3(iface + 0x2b0), s.pivot);
                pose.arm = local(basis, relative);
                pose.valid = norm(sub(world(basis, pose.arm), relative)) < 0.001 &&
                             std::fabs(norm(basis.right) - 1.0) < 0.001 &&
                             std::fabs(norm(basis.up) - 1.0) < 0.001 &&
                             std::fabs(norm(basis.fwd) - 1.0) < 0.001;
            }
            pose.valid = pose.valid && pose.arm.y < -0.01 && norm(pose.arm) < 100.0;
        }
    }
    g_matcher.record({pose, eye, axes, t});
    return res;
}

CamPose resolve_native_pose(const Axes& axes, const uint8_t* pos_bytes, uint64_t t) {
    if (!g_native_ready.load(std::memory_order_relaxed)) return {};
    std::lock_guard<std::mutex> lock(g_native_lock);
    return g_matcher.select(axes, read_fixed_pos(pos_bytes), t);
}

void install_native_cameras() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x6b0dcf48 || nt->OptionalHeader.SizeOfImage != 0x6bbf000) {
        logf(Log::info, "CP2077 engine: native 2.51 camera tracking skipped (build timestamp 0x%08X); keeping first-person profile",
             unsigned(nt->FileHeader.TimeDateStamp));
        return;
    }
    struct Entry {
        unsigned slot, rva;
        NativeGetter* saved;
        NativeGetter detour;
    };
    const Entry entries[5] = {
        {0x47971c0 + 0x370, 0x2029650, &g_foot_matrix, &hk_foot_matrix},
        {0x47ae358 + 0x20, 0x187d290, &g_native_orig[CamFirst], &hk_read_pose<CamFirst>},
        {0x4797120 + 0x20, 0x2026eb0, &g_native_orig[CamFoot], &hk_read_pose<CamFoot>},
        {0x482abc8 + 0x20, 0x26577b0, &g_native_orig[CamDrive], &hk_read_pose<CamDrive>},
        {0x4829a70 + 0x20, 0x26577b0, &g_native_orig[CamHold], &hk_read_pose<CamHold>},
    };
    for (const auto& e : entries) {
        if (*reinterpret_cast<uintptr_t*>(base + e.slot) != uintptr_t(base + e.rva)) {
            logf(Log::info, "CP2077 engine: 2.51 vtable slot mismatch; keeping first-person profile");
            return;
        }
    }
    static const uint8_t vehicle_start[] = {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x20,
                                            0x55, 0x56, 0x57, 0x48, 0x8d, 0x68, 0xc8};
    if (std::memcmp(base + 0x265f770, vehicle_start, sizeof(vehicle_start)) != 0) {
        logf(Log::info, "CP2077 engine: 2.51 vehicle solver signature mismatch; keeping first-person profile");
        return;
    }
    if (!hooks::hook_function(base + 0x265f770, reinterpret_cast<void*>(&hk_vehicle_solve),
                              reinterpret_cast<void**>(&g_vehicle_solve), "CP2077 vehicle_solve")) {
        return;
    }
    for (const auto& e : entries) {
        auto** slot = reinterpret_cast<void**>(base + e.slot);
        *e.saved = reinterpret_cast<NativeGetter>(base + e.rva);
        DWORD old_prot = 0, ignored = 0;
        if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_prot)) return;
        void* expected = reinterpret_cast<void*>(*e.saved);
        void* prev = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(e.detour), expected);
        VirtualProtect(slot, sizeof(void*), old_prot, &ignored);
        if (prev != expected) return;
        g_vtable_slots[g_vtable_slot_count++] = {slot, expected};
    }
    g_native_ready.store(true, std::memory_order_release);
    logf(Log::info, "CP2077 engine: 2.51 native camera tracker active (FP / TPP / Driving / Transition)");
}

void restore_vtable_slots() {
    g_native_ready.store(false, std::memory_order_release);
    for (int i = 0; i < g_vtable_slot_count; ++i) {
        DWORD old_prot = 0, ignored = 0;
        if (g_vtable_slots[i].slot && VirtualProtect(g_vtable_slots[i].slot, sizeof(void*), PAGE_READWRITE, &old_prot)) {
            InterlockedExchangePointer(g_vtable_slots[i].slot, g_vtable_slots[i].original);
            VirtualProtect(g_vtable_slots[i].slot, sizeof(void*), old_prot, &ignored);
        }
    }
    g_vtable_slot_count = 0;
}

// ----------------------------------------------------------------------------------------------------
// Draw Ahead, Live Look Sensitivity, and Weapon Plane Camera hooks
// ----------------------------------------------------------------------------------------------------

using SetFrameCameraFn = void* (*)(void*, void*);
using LookTurnFn = void* (*)(void*, float*, float*, float*, void*, void*);
using PlaneCamerasFn = void* (*)(void*, void*, void*);
using CameraUpdateFn = void* (*)(void*);

SetFrameCameraFn g_orig_set_frame_camera = nullptr;
LookTurnFn g_orig_look_turn = nullptr;
PlaneCamerasFn g_orig_plane_cameras = nullptr;
CameraUpdateFn g_camera_update = nullptr;

std::atomic<bool> g_frame_cam_hooked{false};
std::atomic<bool> g_look_hooked{false};
std::atomic<bool> g_planes_hooked{false};

std::mutex g_ring_lock;
DrawAheadRing g_ring;

std::mutex g_look_lock;
LookSensTracker g_look;

std::atomic<int64_t> g_last_warp_qpc{0};
std::atomic<double> g_reach_us{16000.0};  // smoothed handoff-to-present latency (us)
std::atomic<uint64_t> g_ahead_turned{0};
std::atomic<uint64_t> g_gun_held{0};

void* hk_look_turn(void* self, float* out, float* step, float* zoom, void* something, void* actions) {
    void* const res = g_orig_look_turn(self, out, step, zoom, something, actions);
    if (!g_settings.cp_hud || !out) return res;
    // Cyberpunk action name hashes: CameraMouseX, CameraMouseY, CameraX, CameraY.
    static constexpr uint64_t kNames[4] = {
        0xCEA226A8E3DE8737ull,
        0xCEA225A8E3DE8584ull,
        0x88360689A2878182ull,
        0x88360789A2878335ull,
    };
    double said[4] = {};
    if (actions) {
        const uint8_t* at = nullptr;
        uint32_t count = 0;
        std::memcpy(&at, static_cast<const uint8_t*>(actions) + 8, sizeof(at));
        std::memcpy(&count, static_cast<const uint8_t*>(actions) + 0x14, sizeof(count));
        for (uint32_t i = 0; at && i < count && i < 1024; ++i, at += 0x30) {
            uint64_t name = 0;
            float value = 0.0f;
            std::memcpy(&name, at, sizeof(name));
            std::memcpy(&value, at + 0xC, sizeof(value));
            for (int n = 0; n < 4; ++n)
                if (name == kNames[n]) said[n] = double(value);
        }
    }
    int64_t raw_x = 0, raw_y = 0;
    g_input.read(raw_x, raw_y);
    const int64_t qpc = qpc_now();
    const double dt_sec = step ? double(step[0]) : 0.0;
    const double cur_zoom = zoom ? double(*zoom) : 1.0;
    const bool stick_active = (said[2] != 0.0 || said[3] != 0.0);
    std::lock_guard<std::mutex> lock(g_look_lock);
    g_look.on_look(double(out[2]), double(out[1]), said[0], said[1], stick_active, dt_sec, cur_zoom, qpc, raw_x, raw_y);
    return res;
}

void* hk_set_frame_camera(void* frame, void* camera) {
    void* const res = g_orig_set_frame_camera(frame, camera);
    if (!g_settings.cp_hud || !frame) return res;

    auto* const base_ptr = static_cast<uint8_t*>(frame);
    auto* const stored = reinterpret_cast<float*>(base_ptr + 0x340);
    const double q[4] = {stored[0], stored[1], stored[2], stored[3]};
    const double len2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (!(std::fabs(len2 - 1.0) < 0.01)) return res;

    const int64_t now_qpc = qpc_now();
    const uint64_t now_u = now_us();
    const Axes own = axes_from_quat(q);
    const double pitch = pitch_of(own.fwd);
    constexpr double kSteepest = 1.40;
    const bool level = std::fabs(own.right.z) < 0.02 && std::fabs(pitch) < kSteepest;

    static bool last_level = false;
    uint8_t* const eye = base_ptr + 0x330;
    CamPose profile = resolve_native_pose(own, eye, now_u);
    const CamMode prev_mode = g_active_mode.exchange(profile.mode, std::memory_order_relaxed);
    if (prev_mode != profile.mode) {
        last_level = false;
        logf(Log::info, "CP2077 engine: camera mode -> %s (Draw Ahead %.0f%%)",
             kCamModeNames[profile.mode], double(g_settings.cp_draw_ahead) * 100.0);
    }

    // Consume per-frame look state before computing Draw Ahead.
    bool look_active = false;
    bool has_look_mouse = false;
    int64_t look_x = 0, look_y = 0;
    double stick_yaw_rate = 0.0, stick_pitch_rate = 0.0;
    float sens_yaw_deg = 0.0f, sens_pitch_deg = 0.0f;
    bool sens_ok = false;
    if (g_look_hooked.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lock(g_look_lock);
        look_active = g_look.consume_frame(stick_yaw_rate, stick_pitch_rate, look_x, look_y, has_look_mouse);
        sens_ok = g_settings.cp_native_look && g_look.current_sensitivity(sens_yaw_deg, sens_pitch_deg);
    } else {
        look_active = (camera::follows_mouse() == 1);
    }
    if (!sens_ok) {
        camera::sensitivity(sens_yaw_deg, sens_pitch_deg, nullptr);
        sens_ok = (!g_settings.sens_auto || camera::measured().yaw_ok) && std::fabs(sens_yaw_deg) > 1e-6f;
    }

    const double share = (g_settings.enabled && !profile.pause())
                             ? double(std::clamp(g_settings.cp_draw_ahead, 0.0f, 1.5f))
                             : 0.0;
    const bool warp_active = ms_since(g_last_warp_qpc.load(std::memory_order_relaxed)) < 250.0;
    const double reach_sec = g_reach_us.load(std::memory_order_relaxed) * 1e-6;

    double lead_yaw = 0.0, lead_pitch = 0.0;
    if (share > 0.001 && level && last_level && look_active && camera::follows_mouse() != 0 &&
        sens_ok && warp_active && reach_sec >= 0.001 && reach_sec <= 0.100) {
        // Estimate short-window mouse velocity (5 ms window, zeroed once mouse stops).
        int64_t cur_ix = 0, cur_iy = 0;
        g_input.read(cur_ix, cur_iy);
        double unread_x = has_look_mouse ? double(cur_ix - look_x) : 0.0;
        double unread_y = has_look_mouse ? double(cur_iy - look_y) : 0.0;
        if (std::fabs(unread_x) > 500.0 || std::fabs(unread_y) > 500.0) unread_x = unread_y = 0.0;

        double vel_x = 0.0, vel_y = 0.0;
        const int64_t hz = qpc_freq();
        const int64_t last_ev = g_input.last_event_qpc();
        const double pkt = camera::mouse_packet_period_qpc();
        const int64_t win_ticks = std::max<int64_t>(1, hz * 5 / 1000);
        const int64_t hold_ticks = std::max(win_ticks, int64_t(std::llround(pkt * 1.5)));
        if (last_ev > 0 && now_qpc >= last_ev && now_qpc - last_ev <= hold_ticks) {
            double x1 = double(cur_ix), y1 = double(cur_iy);
            double x0 = x1, y0 = y1;
            bool c1 = false, c0 = false;
            const bool ok1 = camera::mouse_at_f(now_qpc, x1, y1, &c1);
            const bool ok0 = camera::mouse_at_f(now_qpc - win_ticks, x0, y0, &c0);
            if (ok1 && ok0) {
                const double win_sec = double(win_ticks) / double(hz);
                vel_x = (x1 - x0) / win_sec;
                vel_y = (y1 - y0) / win_sec;
            }
        }
        compute_draw_ahead_lead(share, reach_sec, unread_x, unread_y, vel_x, vel_y,
                                double(sens_yaw_deg) * kDeg2Rad, double(sens_pitch_deg) * kDeg2Rad,
                                stick_yaw_rate, stick_pitch_rate, pitch, lead_yaw, lead_pitch);
    }

    // Orbit third-person / driving render eye around its anchor together with the rotation.
    if (profile.valid && (lead_yaw != 0.0 || lead_pitch != 0.0)) {
        int32_t xyz[3];
        std::memcpy(xyz, eye, sizeof(xyz));
        if (translate_eye(profile, own, turned_axes(own, lead_yaw, lead_pitch), xyz)) {
            std::memcpy(eye, xyz, sizeof(xyz));
        } else {
            profile.valid = false;
            lead_yaw = lead_pitch = 0.0;
        }
    }

    HandedEntry entry;
    entry.profile = profile;
    entry.drawn = own;
    std::memcpy(entry.own_q, q, sizeof(entry.own_q));
    entry.lead_yaw_right = lead_yaw;
    entry.lead_pitch_up = lead_pitch;
    entry.handed_qpc = now_qpc;
    int32_t pos_fixed[3];
    std::memcpy(pos_fixed, eye, sizeof(pos_fixed));
    for (int i = 0; i < 3; ++i) entry.pos[i] = double(pos_fixed[i]) / 131072.0;

    if (lead_yaw != 0.0 || lead_pitch != 0.0) {
        double whole[4];
        apply_draw_ahead_quat(q, lead_yaw, lead_pitch, whole);
        for (int i = 0; i < 4; ++i) stored[i] = static_cast<float>(whole[i]);
        const double written[4] = {stored[0], stored[1], stored[2], stored[3]};
        entry.drawn = axes_from_quat(written);
        g_ahead_turned.fetch_add(1, std::memory_order_relaxed);
    }

    {
        std::lock_guard<std::mutex> lock(g_ring_lock);
        g_ring.push(entry);
    }
    last_level = level;
    return res;
}

// Diagnostic probe state (completely idle unless triggered by user button)
probe::HookAddrs g_hook_addrs{};
std::mutex g_probe_lock;
probe::PlaneFrameSnap g_probe_snaps[3]{};
std::atomic<int> g_probe_state{0};  // 0=idle, 1=countdown, 2=capturing, 3=done, 4=failed
std::atomic<int> g_probe_snap_count{0};
std::atomic<int64_t> g_probe_fire_qpc{0};
std::atomic<int64_t> g_probe_cap_start_qpc{0};
std::atomic<bool> g_ads_active{false};

void* hk_plane_cameras(void* a, void* b, void* frame) {
    void* const res = g_orig_plane_cameras(a, b, frame);
    if (!g_settings.cp_hud || !frame) return res;

    auto* const at = static_cast<uint8_t*>(frame);
    const uint8_t* const scene = at + 224;
    const uint8_t* const wplane = at + 224 + 992 * 2;
    float scene_zoom = 1.0f, weapon_zoom = 1.0f;
    std::memcpy(&scene_zoom, scene + 44, 4);
    std::memcpy(&weapon_zoom, wplane + 44, 4);
    g_ads_active.store(weapon_zoom > 1.05f || scene_zoom > 1.05f, std::memory_order_relaxed);

    const bool probing = g_probe_state.load(std::memory_order_relaxed) == 2;
    if (!probing && (!g_settings.cp_gun_still || !g_camera_update)) return res;

    float sq[4];
    std::memcpy(sq, scene + 0x10, sizeof(sq));
    const double q[4] = {sq[0], sq[1], sq[2], sq[3]};
    const Axes scene_axes = axes_from_quat(q);

    double own_q[4] = {};
    double lead_yaw = 0.0, lead_pitch = 0.0;
    int match = 0;
    {
        std::lock_guard<std::mutex> lock(g_ring_lock);
        match = g_ring.match_plane_camera(scene_axes, own_q, &lead_yaw, &lead_pitch);
    }

    if (probing) {
        std::lock_guard<std::mutex> plock(g_probe_lock);
        const int idx = g_probe_snap_count.load(std::memory_order_relaxed);
        if (g_probe_state.load(std::memory_order_relaxed) == 2 && idx < 3) {
            auto& snap = g_probe_snaps[idx];
            snap = probe::PlaneFrameSnap{};
            snap.valid = true;
            void* other = nullptr;
            std::memcpy(&other, at + 9072, sizeof(other));
            snap.has_other_cam = other != nullptr;
            snap.match_kind = match;
            snap.lead_yaw_deg = lead_yaw * (180.0 / 3.14159265358979323846);
            snap.lead_pitch_deg = lead_pitch * (180.0 / 3.14159265358979323846);
            std::memcpy(snap.own_q, own_q, sizeof(snap.own_q));
            std::memcpy(snap.drawn_q, q, sizeof(snap.drawn_q));
            for (int p = 0; p < 4; ++p) {
                const uint8_t* const cam = at + 224 + 992 * p;
                std::memcpy(snap.raw[p], cam, sizeof(snap.raw[p]));
                std::memcpy(snap.quat[p], cam + 0x10, sizeof(snap.quat[p]));
                std::memcpy(&snap.fov[p], cam + 32, 4);
                std::memcpy(&snap.aspect[p], cam + 40, 4);
                std::memcpy(&snap.zoom[p], cam + 44, 4);
                std::memcpy(&snap.near_p[p], cam + 64, 4);
                std::memcpy(&snap.far_p[p], cam + 68, 4);
                std::memcpy(snap.extra[p], cam + 960, 8);
                snap.flags[p] = cam[921];
            }
            g_probe_snap_count.store(idx + 1, std::memory_order_release);
        }
    }

    if (!g_settings.cp_gun_still || !g_camera_update) return res;
    if (match != 2) return res;

    const float back[4] = {float(own_q[0]), float(own_q[1]), float(own_q[2]), float(own_q[3])};
    bool held = false;
    for (int p = 2; p <= 3; ++p) {
        uint8_t* const plane = at + 224 + 992 * p;
        if (std::memcmp(scene + 0x10, plane + 0x10, 16) != 0) continue;
        if ((plane[921] & 1) != 0) continue;
        std::memcpy(plane + 0x10, back, sizeof(back));
        g_camera_update(plane);
        held = true;
    }
    if (held) g_gun_held.fetch_add(1, std::memory_order_relaxed);
    return res;
}

void install_engine_hooks() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return;

    // 1. Frame camera handoff (Draw Ahead)
    {
        static const uint8_t first[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B, 0xD9,
                                        0x48, 0x81, 0xC1, 0x30, 0x03, 0x00, 0x00, 0xE8};
        static const uint8_t after[] = {0x48, 0x8B, 0x93, 0xB8, 0x06, 0x00, 0x00, 0x48, 0x85, 0xD2};
        int found = 0;
        uint8_t* target = find_code_pattern(first, sizeof(first), 4, after, sizeof(after), found);
        if (found == 1 && target) g_hook_addrs.set_frame_camera = target;
        if (found == 1 && target &&
            hooks::hook_function(target, reinterpret_cast<void*>(&hk_set_frame_camera),
                                 reinterpret_cast<void**>(&g_orig_set_frame_camera), "CP2077 set_frame_camera")) {
            g_frame_cam_hooked.store(true, std::memory_order_release);
            logf(Log::info, "CP2077 engine: Draw Ahead hooked at +0x%llX",
                 static_cast<unsigned long long>(target - base));
        } else {
            logf(Log::warning, "CP2077 engine: frame camera handoff not hooked (matches=%d)", found);
        }
    }

    // 2. Look turn function (live sensitivity + ADS zoom + menu pause)
    {
        static const uint8_t first[] = {
            0x4C, 0x89, 0x4C, 0x24, 0x20, 0x4C, 0x89, 0x44, 0x24, 0x18, 0x55, 0x56, 0x41, 0x54, 0x41, 0x55, 0x41,
            0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0x98, 0x48, 0x81, 0xEC, 0x68, 0x01, 0x00, 0x00, 0x44, 0x0F,
            0x29, 0x9C, 0x24, 0x00, 0x01, 0x00, 0x00, 0x4C, 0x8B, 0xE2, 0x44, 0x0F, 0x29, 0xA4, 0x24, 0xF0, 0x00,
            0x00, 0x00, 0x48, 0x8B, 0xF1, 0x44, 0x0F, 0x29, 0xAC, 0x24, 0xE0, 0x00, 0x00, 0x00, 0xE8};
        int found = 0;
        uint8_t* target = find_code_pattern(first, sizeof(first), 0, nullptr, 0, found);
        if (found == 1 && target) g_hook_addrs.look_turn = target;
        if (found == 1 && target &&
            hooks::hook_function(target, reinterpret_cast<void*>(&hk_look_turn),
                                 reinterpret_cast<void**>(&g_orig_look_turn), "CP2077 look_turn")) {
            g_look_hooked.store(true, std::memory_order_release);
            logf(Log::info, "CP2077 engine: live look & ADS zoom sensitivity hooked at +0x%llX",
                 static_cast<unsigned long long>(target - base));
        } else {
            logf(Log::warning, "CP2077 engine: look turn not hooked (matches=%d)", found);
        }
    }

    // 3. Rendering planes camera maker + camera update (keep weapon steady during Draw Ahead)
    {
        static const uint8_t maker[] = {
            0x48, 0x8B, 0xC4, 0x48, 0x89, 0x50, 0x10, 0x48, 0x89, 0x48, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41,
            0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xA8, 0xF8, 0xF6, 0xFF, 0xFF, 0x48, 0x81,
            0xEC, 0xC8, 0x09, 0x00, 0x00, 0x0F, 0x29, 0x70, 0xA8, 0x4D, 0x8D, 0xA0, 0xE0, 0x00, 0x00, 0x00};
        static const uint8_t update[] = {
            0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x10, 0x57, 0x48, 0x81, 0xEC, 0xF0, 0x00, 0x00, 0x00, 0x41,
            0x0F, 0x29, 0x73, 0xE8, 0x4C, 0x8D, 0x49, 0x40, 0x41, 0x0F, 0x29, 0x7B, 0xD8, 0x4C, 0x8D, 0x41,
            0x44, 0x45, 0x0F, 0x29, 0x43, 0xC8, 0x49, 0x8D, 0x43, 0x08, 0x45, 0x0F, 0x29, 0x4B, 0xB8, 0x48};
        int found_maker = 0, found_update = 0;
        uint8_t* maker_ptr = find_code_pattern(maker, sizeof(maker), 0, nullptr, 0, found_maker);
        uint8_t* update_ptr = find_code_pattern(update, sizeof(update), 0, nullptr, 0, found_update);
        if (found_maker == 1 && maker_ptr) g_hook_addrs.plane_cameras = maker_ptr;
        if (found_update == 1 && update_ptr) g_hook_addrs.camera_update = update_ptr;
        if (found_maker == 1 && maker_ptr) {
            if (found_update == 1 && update_ptr) g_camera_update = reinterpret_cast<CameraUpdateFn>(update_ptr);
            if (hooks::hook_function(maker_ptr, reinterpret_cast<void*>(&hk_plane_cameras),
                                     reinterpret_cast<void**>(&g_orig_plane_cameras), "CP2077 plane_cameras")) {
                g_planes_hooked.store(true, std::memory_order_release);
                logf(Log::info, "CP2077 engine: weapon plane camera hooked at +0x%llX (update %s)",
                     static_cast<unsigned long long>(maker_ptr - base), g_camera_update ? "found" : "missing");
            } else {
                g_camera_update = nullptr;
            }
        } else {
            logf(Log::warning, "CP2077 engine: plane camera maker not hooked (matches=%d)", found_maker);
        }
    }

    // 4. Native 2.51 camera mode tracker (gracefully falls back to FP on other patches)
    if (g_frame_cam_hooked.load(std::memory_order_relaxed)) install_native_cameras();
}

std::atomic<bool> g_hooks_tried{false};
std::mutex g_poll_lock;

}  // namespace

// ----------------------------------------------------------------------------------------------------
// Public API
// ----------------------------------------------------------------------------------------------------

bool is_cyberpunk() {
    static const bool yes = check_cyberpunk_exe();
    return yes;
}

void poll() {
    if (!is_cyberpunk() || !g_settings.cp_hud) return;
    if (g_hooks_tried.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(g_poll_lock);
    if (g_hooks_tried.load(std::memory_order_relaxed)) return;
    g_hooks_tried.store(true, std::memory_order_release);
    install_engine_hooks();
}

void shutdown() { restore_vtable_slots(); }

bool match_streamline_camera(const float fwd[3], const float right[3], const float pos[3], bool pos_ok,
                             float& lead_yaw_right, float& lead_pitch_up, int64_t& handed_qpc, int& mode) {
    if (!is_cyberpunk() || !g_settings.cp_hud || !g_frame_cam_hooked.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(g_ring_lock);
    return g_ring.match_streamline(fwd, right, pos, pos_ok, lead_yaw_right, lead_pitch_up, handed_qpc, mode);
}

void note_warp_active(int64_t present_qpc, int64_t matched_handed_qpc) {
    if (!is_cyberpunk() || !g_settings.cp_hud) return;
    g_last_warp_qpc.store(present_qpc, std::memory_order_relaxed);
    if (matched_handed_qpc > 0 && present_qpc > matched_handed_qpc) {
        const double us = qpc_ms(present_qpc - matched_handed_qpc) * 1000.0;
        if (us >= 1000.0 && us <= 100000.0) {
            const double prev = g_reach_us.load(std::memory_order_relaxed);
            const double next = prev + 0.15 * (us - prev);
            g_reach_us.store(next, std::memory_order_relaxed);
        }
    }
}

bool live_sensitivity(float& yaw_deg, float& pitch_deg) {
    if (!is_cyberpunk() || !g_settings.cp_hud || !g_settings.cp_native_look ||
        !g_look_hooked.load(std::memory_order_relaxed))
        return false;
    std::lock_guard<std::mutex> lock(g_look_lock);
    return g_look.current_sensitivity(yaw_deg, pitch_deg);
}

bool is_ads() {
    if (!is_cyberpunk() || !g_settings.cp_hud) return false;
    if (g_planes_hooked.load(std::memory_order_relaxed))
        return g_ads_active.load(std::memory_order_relaxed);
    if (g_look_hooked.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lock(g_look_lock);
        return g_look.zoom > 1.05;
    }
    return false;
}

void request_probe() {
    if (!is_cyberpunk()) return;
    std::lock_guard<std::mutex> plock(g_probe_lock);
    g_probe_snap_count.store(0, std::memory_order_relaxed);
    g_probe_fire_qpc.store(qpc_now() + qpc_freq() * 4, std::memory_order_release);
    g_probe_state.store(1, std::memory_order_release);
    logf(Log::info, "CP2077 probe: armed (firing in 4.0s)");
}

bool tick_probe() {
    const int st = g_probe_state.load(std::memory_order_acquire);
    if (st == 0 || st == 3 || st == 4) return false;
    const int64_t now = qpc_now();
    if (st == 1) {
        if (now < g_probe_fire_qpc.load(std::memory_order_acquire)) return false;
        g_probe_snap_count.store(0, std::memory_order_release);
        g_probe_cap_start_qpc.store(now, std::memory_order_release);
        g_probe_state.store(2, std::memory_order_release);
        logf(Log::info, "CP2077 probe: capturing 3 plane frames + 2-frame D3D12 HUD trace");
        return true;  // tell caller to fire hud::request_trace()
    }
    if (st == 2) {
        const int snaps = g_probe_snap_count.load(std::memory_order_acquire);
        const bool timed_out = qpc_ms(now - g_probe_cap_start_qpc.load(std::memory_order_relaxed)) > 1500.0;
        if (snaps < 3 && !timed_out) return false;
        probe::PlaneFrameSnap local_snaps[3]{};
        int local_count = 0;
        {
            std::lock_guard<std::mutex> plock(g_probe_lock);
            local_count = std::min(3, g_probe_snap_count.load(std::memory_order_relaxed));
            for (int i = 0; i < local_count; ++i) local_snaps[i] = g_probe_snaps[i];
            g_probe_state.store(3, std::memory_order_release);
        }
        const char* mode_name = kCamModeNames[unsigned(g_active_mode.load(std::memory_order_relaxed)) & 3u];
        const float reach_ms = float(g_reach_us.load(std::memory_order_relaxed) * 1e-3);
        const bool ok = probe::write_report(g_hook_addrs, local_snaps, local_count, g_settings.cp_draw_ahead,
                                            g_settings.cp_gun_still, g_settings.cp_native_look,
                                            g_settings.near_exclude, mode_name, reach_ms);
        g_probe_state.store(ok ? 3 : 4, std::memory_order_release);
        logf(ok ? Log::info : Log::warning,
             "CP2077 probe: %s CP2077_Probe.txt (%d plane frames captured)",
             ok ? "wrote" : "failed to write", local_count);
    }
    return false;
}

Status status() {
    Status st;
    st.is_cyberpunk = is_cyberpunk();
    st.frame_cam_hooked = g_frame_cam_hooked.load(std::memory_order_relaxed);
    st.look_hooked = g_look_hooked.load(std::memory_order_relaxed);
    st.planes_hooked = g_planes_hooked.load(std::memory_order_relaxed);
    st.gun_update_found = g_camera_update != nullptr;
    st.native_cam_ready = g_native_ready.load(std::memory_order_relaxed);
    st.cam_mode = kCamModeNames[unsigned(g_active_mode.load(std::memory_order_relaxed)) & 3u];
    st.reach_ms = float(g_reach_us.load(std::memory_order_relaxed) * 1e-3);
    st.ahead_turned = g_ahead_turned.load(std::memory_order_relaxed);
    st.gun_held = g_gun_held.load(std::memory_order_relaxed);
    st.probe_state = g_probe_state.load(std::memory_order_relaxed);
    if (st.probe_state == 1) {
        const double rem = qpc_ms(g_probe_fire_qpc.load(std::memory_order_relaxed) - qpc_now()) * 1e-3;
        st.probe_countdown = float(std::max(0.0, rem));
    }
    if (st.look_hooked) {
        std::lock_guard<std::mutex> lock(g_look_lock);
        st.live_zoom = float(g_look.zoom);
        st.live_sens_ok = g_look.current_sensitivity(st.live_yaw_deg, st.live_pitch_deg);
    }
    return st;
}

}  // namespace r2w::cp_engine
