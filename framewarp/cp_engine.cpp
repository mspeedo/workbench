// Cyberpunk 2077 engine-level integration.
// Engine byte patterns, REDengine camera offsets, and native 2.51 camera tracker
// adapted from chasmlol/reflex2-framewarp-reshade (MIT License).
#include "cp_engine.h"
#include "cp_profile.h"
#include <iterator>
#include "cp_owners.h"
#include <intrin.h>
#include "cp_engine_math.h"
#include "camera.h"
#include "braking.h"
#include "common.h"
#include "live/host.h"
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

namespace abi = cp_profile::abi251;

struct EngineImage {
    uint8_t* base = nullptr;
    const IMAGE_NT_HEADERS* nt = nullptr;
    const cp_profile::Profile* build = nullptr;

    // Only scan readable executable sections of the loaded game image.
    bool code(uint32_t rva, size_t width, cp_profile::Matches* hits = nullptr,
              const cp_profile::Site* site = nullptr) const {
        auto section = IMAGE_FIRST_SECTION(nt);
        constexpr DWORD flags = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            const auto start = section->VirtualAddress, size = section->Misc.VirtualSize;
            if ((section->Characteristics & flags) != flags ||
                !cp_profile::fits(nt->OptionalHeader.SizeOfImage, start, size)) continue;
            if (!hits) {
                if (rva >= start && cp_profile::fits(size, rva - start, width)) return true;
                continue;
            }
            hits->scan(*site, base + start, size, start);
        }
        return false;
    }

    uint8_t* resolve(const cp_profile::Site& site, bool relocate = false) const {
        // A signature alone cannot establish that object layouts are compatible.
        __try {
            bool redirected = false;
            if (build && code(site.rva, site.width())) {
                auto p = base + site.rva;
                if (site.matches(p)) return p;
                redirected = p[0] == 0xe9 || (p[0] == 0xff && p[1] == 0x25);
            }
            cp_profile::Matches hits;
            code(0, 0, &hits, &site);
            const bool use = build && relocate && !redirected && hits.count == 1;
            logf(Log::warning, "CP2077 %s expected +0x%X%s, scan %s (first +0x%X), %s",
                 site.name, site.rva, redirected ? " already redirected" : "",
                 hits.count == 1 ? "unique" : hits.count ? "ambiguous" : "no match",
                 hits.first, use ? "using relocated site" : "skipped");
            return use ? base + hits.first : nullptr;
        } __except(EXCEPTION_EXECUTE_HANDLER) {
            logf(Log::warning, "CP2077 %s unreadable, skipped", site.name);
            return nullptr;
        }
    }
};

const EngineImage& engine_image() {
    static const EngineImage image = []() -> EngineImage {
        auto base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
        auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) return {};
        auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return {};
        return {base, nt, cp_profile::lookup(nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage)};
    }();
    return image;
}

void report_unknown_build(const EngineImage& image) {
    if (!image.nt) {
        logf(Log::warning, "CP2077 invalid PE headers, native hooks disabled");
        return;
    }
    const auto& p = cp_profile::pc251;
    logf(Log::warning, "CP2077 unknown build timestamp 0x%lX size 0x%lX, native hooks disabled. Scanning %s signatures for diagnostics only",
         image.nt->FileHeader.TimeDateStamp, image.nt->OptionalHeader.SizeOfImage, p.version);
    for (auto site : {&p.frame, &p.look, &p.planes, &p.update, &p.vehicle, &p.MappinUpdate,
                      &p.MappinPosition, &p.Paint, &p.Allocate, &p.Quad, &p.Triangles, &p.Text})
        image.resolve(*site);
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
    void* replacement = nullptr;
};
PatchedVtableSlot g_vtable_slots[5]{};
int g_vtable_slot_count = 0;

Vec3 read_fixed_pos(const uint8_t* where) {
    int32_t p[3];
    std::memcpy(p, where, sizeof(p));
    return {double(p[0]) / abi::fixedScale, double(p[1]) / abi::fixedScale, double(p[2]) / abi::fixedScale};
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
    g_stages[0] = {uintptr_t(obj), now_us(), read_float3(out + abi::footPivot), 0.0};
    return res;
}

uintptr_t hk_vehicle_solve(uint8_t* obj, uint8_t* args) {
    if (!g_native_ready.load(std::memory_order_acquire) || !g_settings.cp_hud) return g_vehicle_solve(obj, args);
    const Vec3 anchor = read_float3(args + abi::vehiclePivot);
    const uintptr_t res = g_vehicle_solve(obj, args);
    if (!g_native_ready.load(std::memory_order_relaxed) || !g_settings.cp_hud) return res;
    float length = 0.0f;
    std::memcpy(&length, obj + abi::armLength, 4);
    std::lock_guard<std::mutex> lock(g_native_lock);
    g_stages[1] = {uintptr_t(obj), now_us(), anchor, double(length)};
    return res;
}

template <CamMode mode>
uintptr_t hk_read_pose(uint8_t* iface, uint8_t* out) {
    const uintptr_t res = g_native_orig[mode](iface, out);
    if (!g_native_ready.load(std::memory_order_relaxed) || !g_settings.cp_hud) return res;
    const uintptr_t identity = uintptr_t(iface) - abi::poseInterface;
    float q[4];
    std::memcpy(q, out + abi::poseRotation, sizeof(q));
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
                const Axes basis{read_float3(iface + abi::basisRight), read_float3(iface + abi::basisUp), read_float3(iface + abi::basisForward)};
                const Vec3 relative = sub(read_float3(iface + abi::basisEye), s.pivot);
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

void restore_vtable_slots();

void install_native_cameras() {
    const auto& image = engine_image();
    if (!image.build) return;
    auto base = image.base;
    const auto& b = *image.build;
    struct Entry {
        NativeGetter* saved;
        NativeGetter detour;
    };
    const Entry entries[5] = {
        {&g_foot_matrix, &hk_foot_matrix},
        {&g_native_orig[CamFirst], &hk_read_pose<CamFirst>},
        {&g_native_orig[CamFoot], &hk_read_pose<CamFoot>},
        {&g_native_orig[CamDrive], &hk_read_pose<CamDrive>},
        {&g_native_orig[CamHold], &hk_read_pose<CamHold>},
    };
    static_assert(std::size(entries) == std::size(cp_profile::pc251.cameras));
    for (size_t i = 0; i < std::size(entries); ++i) {
        const auto& slot = b.cameras[i];
        if (!cp_profile::fits(b.imageSize, slot.address, sizeof(void*)) ||
            !image.code(slot.target, 1) ||
            *reinterpret_cast<void**>(base + slot.address) != base + slot.target) {
            logf(Log::warning, "CP2077 camera slot +0x%X mismatch, keeping FP fallback", slot.address);
            return;
        }
    }
    auto vehicle = image.resolve(b.vehicle);
    if (!vehicle) return;
    if (!hooks::hook_function(vehicle, reinterpret_cast<void*>(&hk_vehicle_solve),
                              reinterpret_cast<void**>(&g_vehicle_solve), "CP2077 vehicle_solve")) {
        return;
    }
    for (size_t i = 0; i < std::size(entries); ++i) {
        const auto& e = entries[i];
        auto** slot = reinterpret_cast<void**>(base + b.cameras[i].address);
        *e.saved = reinterpret_cast<NativeGetter>(base + b.cameras[i].target);
        DWORD old_prot = 0, ignored = 0;
        if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_prot)) { restore_vtable_slots(); return; }
        void* expected = reinterpret_cast<void*>(*e.saved);
        void* prev = InterlockedCompareExchangePointer(slot, reinterpret_cast<void*>(e.detour), expected);
        VirtualProtect(slot, sizeof(void*), old_prot, &ignored);
        if (prev != expected) { restore_vtable_slots(); return; }
        g_vtable_slots[g_vtable_slot_count++] = {slot, expected, reinterpret_cast<void*>(e.detour)};
    }
    g_native_ready.store(true, std::memory_order_release);
    logf(Log::info, "CP2077 engine: 2.51 native camera tracker active (FP / TPP / Driving / Transition)");
}

void restore_vtable_slots() {
    g_native_ready.store(false, std::memory_order_release);
    for (int i = 0; i < g_vtable_slot_count; ++i) {
        DWORD old_prot = 0, ignored = 0;
        if (g_vtable_slots[i].slot && VirtualProtect(g_vtable_slots[i].slot, sizeof(void*), PAGE_READWRITE, &old_prot)) {
            InterlockedCompareExchangePointer(g_vtable_slots[i].slot, g_vtable_slots[i].original, g_vtable_slots[i].replacement);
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
std::atomic<float> g_undo_x{0}, g_undo_y{0};
std::atomic<double> g_reach_us{16000.0};  // smoothed handoff-to-present latency (us)
std::atomic<uint64_t> g_ahead_turned{0};
std::atomic<uint64_t> g_gun_held{0};
std::atomic<float> g_last_pitch_rad{0.0f};
std::atomic<bool> g_cam_animated{false};

void* hk_look_turn(void* self, float* out, float* step, float* zoom, void* something, void* actions) {
    void* const res = g_orig_look_turn(self, out, step, zoom, something, actions);
    if (!g_settings.cp_hud || !out) return res;
    double said[4] = {};
    if (actions) {
        const uint8_t* at = nullptr;
        uint32_t count = 0;
        std::memcpy(&at, static_cast<const uint8_t*>(actions) + abi::actionsData, sizeof(at));
        std::memcpy(&count, static_cast<const uint8_t*>(actions) + abi::actionsCount, sizeof(count));
        for (uint32_t i = 0; at && i < count && i < 1024; ++i, at += abi::actionStride) {
            uint64_t name = 0;
            float value = 0.0f;
            std::memcpy(&name, at, sizeof(name));
            std::memcpy(&value, at + abi::actionValue, sizeof(value));
            for (int n = 0; n < 4; ++n)
                if (name == abi::kNames[n]) said[n] = double(value);
        }
    }
    int64_t raw_x = 0, raw_y = 0;
    g_input.read(raw_x, raw_y);
    const int64_t qpc = qpc_now();
    const double dt_sec = step ? double(step[0]) : 0.0;
    const double cur_zoom = zoom ? double(*zoom) : 1.0;
    const bool stick_active = (said[2] != 0.0 || said[3] != 0.0);
    std::lock_guard<std::mutex> lock(g_look_lock);
    const bool suppress_sens = g_cam_animated.load(std::memory_order_relaxed);
    g_look.on_look(double(out[abi::lookYaw]), double(out[abi::lookPitch]),
                   suppress_sens ? 0.0 : said[0], suppress_sens ? 0.0 : said[1],
                   stick_active, dt_sec, cur_zoom, qpc, raw_x, raw_y);
    return res;
}

void* hk_set_frame_camera(void* frame, void* camera) {
    void* const res = g_orig_set_frame_camera(frame, camera);
    if (!g_settings.cp_hud || !frame) return res;

    auto* const base_ptr = static_cast<uint8_t*>(frame);
    auto* const stored = reinterpret_cast<float*>(base_ptr + abi::frameRotation);
    const double q[4] = {stored[0], stored[1], stored[2], stored[3]};
    const double len2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (!(std::fabs(len2 - 1.0) < 0.01)) return res;

    const int64_t now_qpc = qpc_now();
    const uint64_t now_u = now_us();
    const Axes own = axes_from_quat(q);
    const double pitch = pitch_of(own.fwd);
    g_last_pitch_rad.store(float(pitch), std::memory_order_relaxed);
    constexpr double kSteepest = 1.40;
    const bool level = std::fabs(own.right.z) < 0.02 && std::fabs(pitch) < kSteepest;

    static bool last_level = false;
    uint8_t* const eye = base_ptr + abi::frameEye;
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
        sens_ok = g_settings.cp_native_look && profile.mode == CamFirst &&
                  g_look.current_sensitivity(sens_yaw_deg, sens_pitch_deg);
    } else {
        look_active = (camera::follows_mouse() == 1);
    }
    static unsigned no_look_streak = 0;
    if (g_look_hooked.load(std::memory_order_relaxed)) {
        no_look_streak = look_active ? 0 : std::min(no_look_streak + 1, 16u);
    } else {
        no_look_streak = 0;
    }
    if (!sens_ok) {
        camera::sensitivity(sens_yaw_deg, sens_pitch_deg, nullptr);
        sens_ok = (!g_settings.sens_auto || camera::measured().yaw_ok) && std::fabs(sens_yaw_deg) > 1e-6f;
    }
    static bool has_prev_yaw = false;
    static double prev_cam_yaw_deg = 0.0;
    static int64_t prev_mouse_x = 0;
    static int64_t prev_cam_qpc = 0;
    static int64_t last_clamp_qpc = 0;
    static unsigned cam_clamp_streak = 0;
    {
        int64_t cur_mx = 0, cur_my = 0;
        g_input.read(cur_mx, cur_my);
        const int64_t ref_mx = has_look_mouse ? look_x : cur_mx;
        const double cam_yaw_deg = std::atan2(own.fwd.x, own.fwd.y) * (180.0 / 3.14159265358979323846);
        const bool continuous = has_prev_yaw && prev_cam_qpc != 0 && ms_since(prev_cam_qpc) < 100.0;
        if (continuous && sens_ok && std::fabs(sens_yaw_deg) > 1e-5f) {
            double dcam = cam_yaw_deg - prev_cam_yaw_deg;
            if (dcam > 180.0) dcam -= 360.0;
            if (dcam < -180.0) dcam += 360.0;
            const double exp_deg = double(ref_mx - prev_mouse_x) * double(sens_yaw_deg);
            if (std::fabs(exp_deg) >= 0.8 && std::fabs(exp_deg) < 40.0) {
                const double prog = dcam / exp_deg;
                if (prog < 0.45) {
                    cam_clamp_streak = std::min(cam_clamp_streak + 1, 16u);
                    last_clamp_qpc = now_qpc;
                } else if (prog >= 0.65) {
                    cam_clamp_streak = 0;
                }
            } else if (cam_clamp_streak > 0 && last_clamp_qpc != 0 && ms_since(last_clamp_qpc) > 350.0) {
                cam_clamp_streak = 0;
            }
        } else if (!sens_ok || !continuous) {
            cam_clamp_streak = 0;
        }
        prev_cam_yaw_deg = cam_yaw_deg;
        prev_mouse_x = ref_mx;
        prev_cam_qpc = now_qpc;
        has_prev_yaw = true;
    }
    static int64_t anim_hold_qpc = 0;
    const bool rolled = std::fabs(own.right.z) >= 0.005;
    const bool anim_now = rolled || profile.pause() || no_look_streak >= 2 || cam_clamp_streak >= 2;
    if (anim_now) anim_hold_qpc = now_qpc;
    const bool anim_held = anim_now || (anim_hold_qpc != 0 && ms_since(anim_hold_qpc) < 120.0);
    g_cam_animated.store(anim_held, std::memory_order_relaxed);
    const float cur_ws = warp_scale();

    double share = (g_settings.enabled && !profile.pause() && cur_ws >= 0.999f && profile.mode != CamDrive)
                       ? double(std::clamp(g_settings.cp_draw_ahead, 0.0f, 1.5f))
                       : 0.0;
    if (share > 0.0 && g_settings.fg_support && !g_settings.fg_fresh_mouse)
        share *= std::clamp(double(g_settings.fg_advance_percent), 0.0, 100.0) * 0.01;
    const bool warp_active = ms_since(g_last_warp_qpc.load(std::memory_order_relaxed)) < 250.0;
    const double reach_sec = g_reach_us.load(std::memory_order_relaxed) * 1e-6;

    static thread_local braking::Axis brake_x, brake_y;
    const bool braking_enabled = g_settings.cp_braking;
    double lead_yaw = 0.0, lead_pitch = 0.0;
    if (share > 0.001 && level && last_level && look_active && camera::follows_mouse() != 0 &&
        sens_ok && warp_active && reach_sec >= 0.001 && reach_sec <= 0.100) {
        // Estimate short-window mouse velocity (5 ms window, zeroed once mouse stops).
        int64_t cur_ix = 0, cur_iy = 0;
        const int64_t last_ev = g_input.read(cur_ix, cur_iy);
        double unread_x = has_look_mouse ? double(cur_ix - look_x) : 0.0;
        double unread_y = has_look_mouse ? double(cur_iy - look_y) : 0.0;
        if (std::fabs(unread_x) > 500.0 || std::fabs(unread_y) > 500.0) unread_x = unread_y = 0.0;

        double vel_x = 0.0, vel_y = 0.0;
        const int64_t hz = qpc_freq();
        const int64_t win_ticks = std::max<int64_t>(1, hz * 5 / 1000);
        camera::MouseWindow samples;
        if (last_ev > 0 && now_qpc >= last_ev &&
            camera::mouse_window(now_qpc, win_ticks, braking_enabled, samples)) {
            const int64_t hold_ticks = std::max(win_ticks, int64_t(std::llround(samples.packet_ticks * 1.5)));
            if (now_qpc - last_ev <= hold_ticks) {
                const double win_sec = double(win_ticks) / double(hz);
                vel_x = (samples.x[0] - samples.x[1]) / win_sec;
                vel_y = (samples.y[0] - samples.y[1]) / win_sec;
                if (braking_enabled) {
                    const double period = samples.packet_ticks / hz;
                    const double age = double(now_qpc - last_ev) / hz;
                    const double horizon = share * reach_sec;
                    vel_x = brake_x.limit(vel_x, samples.x, win_sec, period, age, horizon,
                        sens_yaw_deg * kDeg2Rad, g_undo_x.load(std::memory_order_relaxed), now_qpc, hz, true);
                    vel_y = brake_y.limit(vel_y, samples.y, win_sec, period, age, horizon,
                        sens_pitch_deg * kDeg2Rad, g_undo_y.load(std::memory_order_relaxed), now_qpc, hz, true);
                }
            }
        }
        compute_draw_ahead_lead(share, reach_sec, unread_x, unread_y, vel_x, vel_y,
                                double(sens_yaw_deg) * kDeg2Rad, double(sens_pitch_deg) * kDeg2Rad,
                                stick_yaw_rate, stick_pitch_rate, pitch, lead_yaw, lead_pitch);
    }

    if (!braking_enabled || !share || !warp_active || !look_active || !level || !sens_ok)
        brake_x = brake_y = {};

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
    for (int i = 0; i < 3; ++i) entry.pos[i] = double(pos_fixed[i]) / abi::fixedScale;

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

void* hk_plane_cameras(void* a, void* b, void* frame) {
    void* const res = g_orig_plane_cameras(a, b, frame);
    if (!g_settings.cp_hud || !frame || !g_settings.cp_gun_still || !g_camera_update) return res;

    auto* const at = static_cast<uint8_t*>(frame);
    const uint8_t* const scene = at + abi::planeStart;
    float sq[4];
    std::memcpy(sq, scene + abi::planeRotation, sizeof(sq));
    const double q[4] = {sq[0], sq[1], sq[2], sq[3]};
    const Axes scene_axes = axes_from_quat(q);

    double own_q[4] = {};
    int match = 0;
    {
        std::lock_guard<std::mutex> lock(g_ring_lock);
        match = g_ring.match_plane_camera(scene_axes, own_q);
    }

    if (match != 2) return res;

    const float back[4] = {float(own_q[0]), float(own_q[1]), float(own_q[2]), float(own_q[3])};
    bool held = false;
    for (unsigned p = abi::weaponFirst; p <= abi::weaponLast; ++p) {
        uint8_t* const plane = at + abi::planeStart + abi::planeStride * p;
        if (std::memcmp(scene + abi::planeRotation, plane + abi::planeRotation, 16) != 0) continue;
        if ((plane[abi::planeFlags] & 1) != 0) continue;
        std::memcpy(plane + abi::planeRotation, back, sizeof(back));
        g_camera_update(plane);
        held = true;
    }
    if (held) g_gun_held.fetch_add(1, std::memory_order_relaxed);
    return res;
}

#include "cp_weapon.inc"

void install_engine_hooks() {
    const auto& image = engine_image();
    if (!image.build) return;
    const auto& b = *image.build;
    logf(Log::info, "CP2077 native profile %s", b.version);
    auto frame = image.resolve(b.frame, true);
    auto look = image.resolve(b.look, true);
    if (look && hooks::hook_function(look, reinterpret_cast<void*>(&hk_look_turn),
                                     reinterpret_cast<void**>(&g_orig_look_turn), "CP2077 look_turn"))
        g_look_hooked.store(true, std::memory_order_release);
    if (!frame || !hooks::hook_function(frame, reinterpret_cast<void*>(&hk_set_frame_camera),
                                         reinterpret_cast<void**>(&g_orig_set_frame_camera), "CP2077 set_frame_camera"))
        return;
    g_frame_cam_hooked.store(true, std::memory_order_release);
    auto planes = image.resolve(b.planes, true);
    auto update = image.resolve(b.update, true);
    if (planes && update) {
        g_camera_update = reinterpret_cast<CameraUpdateFn>(update);
        if (hooks::hook_function(planes, reinterpret_cast<void*>(&hk_plane_cameras),
                                 reinterpret_cast<void**>(&g_orig_plane_cameras), "CP2077 plane_cameras"))
            g_planes_hooked.store(true, std::memory_order_release);
        else g_camera_update = nullptr;
    }
    install_native_cameras();
    weapon::install(image);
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

#include "cp_marker.inc"

std::atomic<uint32_t> g_marker_last_count{0};
std::atomic<uint64_t> g_marker_last_match_ms{0};

unsigned marker_epoch(){return marker::ownershipEpoch.load(std::memory_order_relaxed);}
bool markers_active() { return marker::active(); }
bool marker_regions(uint32_t present_token, MarkerList& out,unsigned& available) {
    std::lock_guard<std::mutex> l(marker::regionLock);
    const uint64_t now=GetTickCount64();
    if(now-marker::lastLookup>=100) marker::pairing={};
    marker::lastLookup=now;
    available=0;
    // Keep diagnostic availability bits for -1, 0, -2 and +1.
    constexpr int offsets[]={-1,0,-2,1};
    for(int i=0;i<4;++i){
        const auto token=present_token+uint32_t(offsets[i]);
        const auto& a=marker::regionRing[token%8];
        if(a.token==token && a.count && now-a.stamp<100)available|=1u<<i;
    }
    int off=-1;
    if(marker::pairing.take(present_token,available,&off)){
        static std::atomic<int> lastLoggedOff{-1};
        if(lastLoggedOff.exchange(off,std::memory_order_relaxed)!=off)
            logf(Log::info,"CP world marker token offset -> %+d",off);
        const auto& src=marker::regionRing[(present_token+uint32_t(off))%8];
        out.ui=src.ui;
        out.token=src.token;
        out.stamp=src.stamp;
        out.width=src.width;
        out.height=src.height;
        out.count=src.count;
        out.extras=src.extras;
        std::copy_n(src.regions,src.count,out.regions);
        g_marker_last_count.store(out.count,std::memory_order_relaxed);
        g_marker_last_match_ms.store(now,std::memory_order_relaxed);
        return true;
    }
    if (now - g_marker_last_match_ms.load(std::memory_order_relaxed) > 250)
        g_marker_last_count.store(0, std::memory_order_relaxed);
    return false;
}
static std::atomic<bool> resetRequested{false};
void request_marker_reset() { resetRequested.store(true,std::memory_order_release); }

bool update_marker_capture(bool driving) {
    if(!is_cyberpunk()) return false;
    const bool wanted=!driving && g_settings.cp_hud && g_settings.cp_hud_fix &&
        g_settings.enabled && !g_settings.present_mode && g_settings.fg_support;
    const bool running=marker::enabled.load(std::memory_order_relaxed);
    const int current=marker::state.load(std::memory_order_acquire);
    if(current<2) return false;
    const bool transition=wanted!=running || (wanted && current==3);
    if((!transition || current==4) && !resetRequested.load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> guard(marker::faultLock);
    const bool manual=resetRequested.exchange(false,std::memory_order_acq_rel);
    if(manual) {
        marker::enabled=false;
        marker::recovery={};
        marker::state.store(2,std::memory_order_release);
    }
    if(!wanted) {
        marker::enabled=false;
        marker::recovery.healthySince=0;
        g_marker_last_count=0;
        return running || manual;
    }
    const auto now=GetTickCount64();
    const int state=marker::state.load(std::memory_order_acquire);
    if(state==4 || (state==3 && !marker::recovery.ready(now))) return false;
    marker::enabled=false;
    marker::clearCapture();
    marker::faults={};
    marker::recovery.resumed(now);
    g_marker_last_count=0;
    marker::state.store(2,std::memory_order_release);
    marker::enabled.store(true,std::memory_order_release);
    if(state==3) logf(Log::info,"CP marker capture automatically re-armed");
    return true;
}

void poll() {
    if (!is_cyberpunk()) return;
    const bool requested=g_settings.cp_hud && g_settings.cp_hud_fix &&
                         g_settings.enabled && !g_settings.present_mode && g_settings.fg_support;
    if (!g_settings.cp_hud) return;
    if (!engine_image().build) {
        if (!g_hooks_tried.load(std::memory_order_acquire) && !g_hooks_tried.exchange(true)) {
            marker::state = -1;
            report_unknown_build(engine_image());
        }
        return;
    }
    if (requested && marker::state==0) {
        std::lock_guard<std::mutex> pending(g_poll_lock);
        if(marker::state==0) {
            const bool ok=marker::install();
            marker::state=ok?2:-1;
            if(!ok) logf(Log::warning,"CP world marker fix unavailable for this build or hook configuration");
        }
    }
    if (g_hooks_tried.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(g_poll_lock);
    if (g_hooks_tried.load(std::memory_order_relaxed)) return;
    g_hooks_tried.store(true, std::memory_order_release);
    install_engine_hooks();
}

void shutdown() { marker::enabled=false; weapon::g_enabled.store(false, std::memory_order_release); restore_vtable_slots(); }

bool match_streamline_camera(const float fwd[3], const float right[3], const float pos[3], bool pos_ok,
                             float& lead_yaw_right, float& lead_pitch_up, int64_t& handed_qpc, int& mode) {
    if (!is_cyberpunk() || !g_settings.cp_hud || !g_frame_cam_hooked.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(g_ring_lock);
    return g_ring.match_streamline(fwd, right, pos, pos_ok, lead_yaw_right, lead_pitch_up, handed_qpc, mode);
}

void note_warp_active(int64_t present_qpc, int64_t matched_handed_qpc, float yaw_limit, float pitch_limit) {
    if (!is_cyberpunk() || !g_settings.cp_hud) return;
    g_last_warp_qpc.store(present_qpc, std::memory_order_relaxed);
    if (matched_handed_qpc > 0 && present_qpc > matched_handed_qpc) {
        g_undo_x.store(yaw_limit, std::memory_order_relaxed);
        g_undo_y.store(pitch_limit, std::memory_order_relaxed);
        const double us = qpc_ms(present_qpc - matched_handed_qpc) * 1000.0;
        const double prev = g_reach_us.load(std::memory_order_relaxed);
        if (us >= 1000.0 && us <= 60000.0 && (prev <= 4000.0 || us <= prev * 1.8)) {
            const double next = prev + 0.15 * (us - prev);
            g_reach_us.store(next, std::memory_order_relaxed);
        }
    }
}

bool live_sensitivity(float& yaw_deg, float& pitch_deg) {
    if (!is_cyberpunk() || !g_settings.cp_hud || !g_settings.cp_native_look ||
        !g_look_hooked.load(std::memory_order_relaxed) ||
        g_active_mode.load(std::memory_order_relaxed) != CamFirst)
        return false;
    std::lock_guard<std::mutex> lock(g_look_lock);
    return g_look.current_sensitivity(yaw_deg, pitch_deg);
}

bool is_driving() {
    return is_cyberpunk() && g_settings.cp_hud && g_settings.cp_pause_driving &&
           g_native_ready.load(std::memory_order_relaxed) &&
           g_active_mode.load(std::memory_order_relaxed) == CamDrive;
}

bool is_camera_animated() {
    return is_cyberpunk() && g_settings.cp_hud &&
           g_frame_cam_hooked.load(std::memory_order_relaxed) &&
           g_cam_animated.load(std::memory_order_relaxed);
}

float warp_scale() {
    if (!is_cyberpunk() || !g_settings.cp_hud || !g_frame_cam_hooked.load(std::memory_order_relaxed))
        return 1.0f;
    static std::atomic<int64_t> s_start_qpc{0};
    static std::atomic<float> s_start_val{1.0f};
    static std::atomic<float> s_target{1.0f};
    static std::mutex s_ramp_lock;

    const float want = g_cam_animated.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
    float cur_target = s_target.load(std::memory_order_relaxed);
    float cur_start = s_start_val.load(std::memory_order_relaxed);
    int64_t start_qpc = s_start_qpc.load(std::memory_order_relaxed);

    auto eval = [](float sv, float tv, int64_t sq) -> float {
        if (sq == 0 || std::fabs(tv - sv) < 1e-4f) return tv;
        const double dur = (tv < sv) ? 45.0 : 120.0;
        const double u = std::clamp(ms_since(sq) / dur, 0.0, 1.0);
        const double sm = u * u * (3.0 - 2.0 * u);
        return float(sv + (tv - sv) * sm);
    };

    if (want != cur_target) {
        std::lock_guard<std::mutex> lk(s_ramp_lock);
        cur_target = s_target.load(std::memory_order_relaxed);
        if (want != cur_target) {
            cur_start = eval(s_start_val.load(std::memory_order_relaxed), cur_target,
                             s_start_qpc.load(std::memory_order_relaxed));
            start_qpc = qpc_now();
            s_start_val.store(cur_start, std::memory_order_relaxed);
            s_start_qpc.store(start_qpc, std::memory_order_relaxed);
            s_target.store(want, std::memory_order_release);
            cur_target = want;
        }
    }
    return eval(cur_start, cur_target, start_qpc);
}

bool weapon_bounds(float vfov_rad, float aspect, float max_limit,
                   float& u0, float& v0, float& u1, float& v1, float& zmax, bool& out_empty) {
    if (!is_cyberpunk()) return false;
    return weapon::compute(vfov_rad, aspect, g_last_pitch_rad.load(std::memory_order_relaxed),
                           max_limit, u0, v0, u1, v1, zmax, out_empty);
}

Status status() {
    Status st;
    st.is_cyberpunk = is_cyberpunk();
    st.native_build = st.is_cyberpunk && engine_image().build;
    st.frame_cam_hooked = g_frame_cam_hooked.load(std::memory_order_relaxed);
    st.look_hooked = g_look_hooked.load(std::memory_order_relaxed);
    st.planes_hooked = g_planes_hooked.load(std::memory_order_relaxed);
    st.gun_update_found = g_camera_update != nullptr;
    st.native_cam_ready = g_native_ready.load(std::memory_order_relaxed);
    st.cam_mode = kCamModeNames[unsigned(g_active_mode.load(std::memory_order_relaxed)) & 3u];
    st.reach_ms = float(g_reach_us.load(std::memory_order_relaxed) * 1e-3);
    st.ahead_turned = g_ahead_turned.load(std::memory_order_relaxed);
    st.gun_held = g_gun_held.load(std::memory_order_relaxed);
    st.marker_state = marker::state.load(std::memory_order_acquire);
    if(st.marker_state==2 && is_driving()) st.marker_state=5;
    if(st.marker_state==2 && GetTickCount64()-g_marker_last_match_ms.load(std::memory_order_relaxed)<250)
        st.marker_last_count=g_marker_last_count.load(std::memory_order_relaxed);
    st.weapon_bounds_hooked = weapon::g_hooked.load(std::memory_order_relaxed);
    st.weapon_bounds_active = weapon::g_last_active.load(std::memory_order_relaxed);
    st.weapon_bounds_holstered = weapon::g_last_holstered.load(std::memory_order_relaxed);
    st.weapon_bounds_zmax = weapon::g_last_zmax.load(std::memory_order_relaxed);
    st.weapon_bounds_len = weapon::g_last_weap_len.load(std::memory_order_relaxed);
    std::memcpy(st.weapon_bounds_box, weapon::g_last_box, sizeof(st.weapon_bounds_box));
    if (st.look_hooked) {
        std::lock_guard<std::mutex> lock(g_look_lock);
        st.live_zoom = float(g_look.zoom);
        st.live_sens_ok = g_look.current_sensitivity(st.live_yaw_deg, st.live_pitch_deg);
    }
    return st;
}

}  // namespace r2w::cp_engine
