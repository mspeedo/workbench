// Inside hooks.cpp, after MinHook initialization.
// Cooperative UE5.5 Draw Ahead:
//  - APlayerCameraManager::ProcessViewRotation injects +lead into ControlRotation before
//    SetControlRotation / Pawn::FaceRotation so camera, first-person arms, weapon, scopes,
//    and lasers all rotate together (keeping weapon_mask 100% centered), and always undoes
//    the previous frame's lead on entry (zero drift).
//  - UCameraComponent::GetCameraView observes the final FMinimalViewInfo read-only (including
//    head-bob/recoil/FOV) so Streamline matching and ADS calibration stay exact.
namespace camera_probe {
using GetView = void (*)(void*, float, void*);
using ProcessViewRot = void (*)(void*, float, double*, double*);
GetView original = nullptr;
ProcessViewRot original_pvr = nullptr;

bool write_rot1(void* dst, double val) {
    __try {
        std::memcpy(dst, &val, sizeof(val));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool write_rot2(void* dst, const double rot[2]) {
    __try {
        std::memcpy(dst, rot, 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool return_rotation(void* out, const s2cam::View& v, s2ahead::Lead lead) {
    const double rotation[2] = {v.pitch + lead.pitch / s2ahead::rad, v.yaw + lead.yaw / s2ahead::rad};
    return write_rot2(static_cast<unsigned char*>(out) + offsetof(s2cam::View, pitch), rotation);
}

void read_mouse_vel(int64_t now, int64_t hz, int64_t& x, int64_t& y,
                    double& vx, double& vy, double& conf_x, double& conf_y) {
    x = 0; y = 0; vx = 0; vy = 0; conf_x = 0; conf_y = 0;
    const auto ev = g_input.read(x, y);
    if (ev <= 0 || ev > now || hz <= 0) return;
    const int64_t short_ticks = std::max<int64_t>(1, hz * 4 / 1000);
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    if (!camera::mouse_at_f(ev, x2, y2) ||
        !camera::mouse_at_f(ev - short_ticks, x1, y1) ||
        !camera::mouse_at_f(ev - 2 * short_ticks, x0, y0)) return;
    const double short_sec = double(short_ticks) / double(hz);
    const double age_sec = double(now - ev) / double(hz);
    const double pkt_sec = camera::mouse_packet_period_qpc() / double(hz);
    vx = s2ahead::adaptive_velocity(x2 - x1, x1 - x0, short_sec, age_sec, pkt_sec, conf_x);
    vy = s2ahead::adaptive_velocity(y2 - y1, y1 - y0, short_sec, age_sec, pkt_sec, conf_y);
}

void hook_pvr(void* pcm, float dt, double* out_rot, double* out_delta) {
    namespace a = s2ahead;
    const auto id = reinterpret_cast<uintptr_t>(pcm);
    const int64_t hz = qpc_freq(), now = qpc_now();
    // 1. Safely undo any previously applied yaw lead before UE processes new mouse input.
    //    Validates owner, staleness, and incoming rotation (handling 360° wrap and external resets).
    // Restore both axes independently even after the experiment is disabled.
    bool allow_prediction=true;
    if (a::pvr_has_applied.load(std::memory_order_relaxed) && out_rot) {
        std::lock_guard<std::mutex> l(a::guard);
        allow_prediction=a::pvr.restore(id,now,hz,
            [&](double& yaw){ return safe_read(out_rot+1,&yaw,sizeof(yaw)); },
            [&](double yaw){ return write_rot1(out_rot+1,yaw); });
        const bool pitch_ok=a::pitch_pvr.restore(id,now,hz,
            [&](double& pitch){ return safe_read(out_rot,&pitch,sizeof(pitch)); },
            [&](double pitch){ return write_rot1(out_rot,pitch); });
        allow_prediction=allow_prediction && pitch_ok;
        a::pvr_has_applied.store(a::pvr.has_applied || a::pitch_pvr.has_applied,std::memory_order_relaxed);
    }

    original_pvr(pcm, dt, out_rot, out_delta);
    if (!allow_prediction) return;

    // 2. Apply predicted yaw lead to OutViewRotation.Yaw before SetControlRotation / FaceRotation.
    if (!s2cam::armed.load(std::memory_order_relaxed) || !out_rot || !pcm) return;
    const auto amount = a::percent.load(std::memory_order_relaxed);
    if (!amount) return;
    double rot[3]{};
    if (!safe_read(out_rot, rot, sizeof(rot)) || !std::isfinite(rot[0]) || !std::isfinite(rot[1])) return;
    const double raw_pitch = std::remainder(rot[0], 360.0);
    const int64_t apply_now = qpc_now();

    std::lock_guard<std::mutex> l(a::guard);
    if (!a::percent.load()) return;
    // Never let an unrelated camera manager clobber an active pending restoration for the main camera.
    if (a::pvr.has_applied || a::pitch_pvr.has_applied) return;
    const bool vertical=a::delayed_pitch.load(std::memory_order_relaxed);
    auto apply_pitch=[&](double angle) {
        if (!vertical || !angle || !std::isfinite(angle) || std::abs(raw_pitch+angle/a::rad)>81.) return;
        const double predicted=rot[0]+angle/a::rad;
        if (write_rot1(out_rot,predicted)) {
            a::pitch_pvr={id,0,a::pvr.stamp,rot[0],predicted,{0,angle},{0,angle},true};
            a::pvr_has_applied.store(true,std::memory_order_relaxed);
        }
    };
    // Deduplicate repeat calls within the same UE tick (<2 ms) without depending on Reflex marker timing.
    if (a::pvr.pcm == id && apply_now >= a::pvr.stamp && apply_now - a::pvr.stamp < hz / 500) {
        if (a::pitch_pvr.pcm==id && a::pitch_pvr.stamp==a::pvr.stamp)
            apply_pitch(a::pitch_pvr.lead.pitch);
        if (a::pvr.lead.yaw != 0) {
            const double pred_angle = rot[1] + a::pvr.lead.yaw / a::rad;
            if (write_rot1(out_rot + 1, pred_angle)) {
                a::pvr.orig_angle = rot[1];
                a::pvr.pred_angle = pred_angle;
                a::pvr.applied = a::pvr.lead;
                a::pvr.has_applied = true;
                a::pvr_has_applied.store(true, std::memory_order_relaxed);
            }
        }
        return;
    }

    a::Lead lead{};
    double next_pitch=0;
    if (a::tracker.can_predict(apply_now, hz, raw_pitch) && camera::follows_mouse() == 1) {
        int64_t x = 0, y = 0;
        double vx = 0, vy = 0, cx = 0, cy = 0;
        read_mouse_vel(apply_now, hz, x, y, vx, vy, cx, cy);
        // original_pvr already applied this tick's OutDeltaRot; do not double-count unread counts.
        // Keep yaw and its cap independent of the longer pitch horizon.
        lead = a::tracker.predict(amount * .01, raw_pitch, 0.0, 0.0, vx, 0.0, cx);
        lead.pitch = 0.0;
        if (vertical && a::tracker.real_period>0)
            next_pitch=a::tracker.predict(amount*.01,raw_pitch,0,0,0,vy,cy,a::tracker.real_period).pitch;
    }
    a::pvr = {id, 0, apply_now, rot[1], rot[1], lead, {}, false};
    apply_pitch(next_pitch);
    if (lead.yaw != 0) {
        const double pred_angle = rot[1] + lead.yaw / a::rad;
        if (write_rot1(out_rot + 1, pred_angle)) {
            a::pvr.pred_angle = pred_angle;
            a::pvr.applied = lead;
            a::pvr.has_applied = true;
            a::pvr_has_applied.store(true, std::memory_order_relaxed);
        } else {
            a::pvr.lead = {};
        }
    }
}

void observe_pvr_view(void* component, const s2cam::Sample& s) {
    namespace a = s2ahead;
    const auto frame = a::marker.load(std::memory_order_acquire);
    if (!frame || !component) return;
    const auto token = uint32_t(frame);
    if (a::observed_token.load(std::memory_order_relaxed) == token) return;
    const auto id = reinterpret_cast<uintptr_t>(component);
    const int64_t hz = qpc_freq(), now = s.time;
    std::lock_guard<std::mutex> l(a::guard);
    if (!a::percent.load() || a::marker.load() != frame) return;
    auto& tracker = a::tracker;
    auto& h = tracker.entries[token % 16];
    if (h.source && h.token == token && now >= h.stamp && now - h.stamp < hz / 10) {
        a::observed_token.store(token, std::memory_order_relaxed);
        return;
    }

    const auto& ref = g_refs[frame % 64];
    if (ref.frame.load(std::memory_order_acquire) != frame) return;
    const int64_t time = ref.qpc.load();
    if (!time || time > now || now - time > hz / 20 || ref.frame.load() != frame) return;
    const int64_t mx = ref.x.load(), my = ref.y.load();

    // Yaw is visible immediately. Drain the previous pitch even when the
    // vertical checkbox was just cleared or the mouse has stopped.
    a::Lead lead = (a::pvr.has_applied && now >= a::pvr.stamp && now - a::pvr.stamp < hz / 10)
        ? a::pvr.applied : a::Lead{};
    lead.pitch=tracker.rendered_pitch(id,token,now,hz);
    s2cam::View raw = s.pose;
    if (lead.yaw != 0 || lead.pitch != 0) {
        raw.pitch -= lead.pitch / a::rad;
        raw.yaw = std::remainder(raw.yaw - lead.yaw / a::rad, 360.0);
    }
    // Stamp at GetCameraView (end of tick, right before render) so reach matches render-to-present latency.
    h = {id, now, token, raw, lead};
    h.next_pitch=a::take_pitch(now,hz);
    h.mx = mx;
    h.my = my;
    h.held = tracker.held(h);
    a::observed_token.store(token, std::memory_order_relaxed);
}

void predict_view(void* component, void* out, const s2cam::Sample& s) {
    namespace a = s2ahead;
    const auto frame = a::marker.load(std::memory_order_acquire);
    if (!frame || !component) return;
    const auto token = uint32_t(frame);
    const auto id = reinterpret_cast<uintptr_t>(component);
    const int64_t hz = qpc_freq(), now = s.time;
    std::lock_guard<std::mutex> l(a::guard);
    const auto amount = a::percent.load();
    if (!amount || a::marker.load() != frame) return;
    auto& tracker = a::tracker;
    auto& h = tracker.entries[token % 16];
    if (h.source && h.token == token && now >= h.stamp && now - h.stamp < hz / 10) {
        if (h.source == id && !h.done && h.turned() && s.pose.yaw == h.raw.yaw &&
            s.pose.pitch == h.raw.pitch && s.pose.hfov == h.raw.hfov)
            return_rotation(out, s.pose, h.lead);
        return;
    }
    const auto& ref = g_refs[frame % 64];
    if (ref.frame.load(std::memory_order_acquire) != frame) return;
    const int64_t time = ref.qpc.load(), mx = ref.x.load(), my = ref.y.load();
    if (!time || time > now || now - time > hz / 20 || ref.frame.load() != frame) return;
    h = {id, now, token, s.pose};
    h.mx = mx;
    h.my = my;
    h.held = tracker.held(h);
    if (!tracker.eligible(h, hz) || camera::follows_mouse() != 1) return;
    int64_t x = 0, y = 0;
    double vx = 0, vy = 0, cx = 0, cy = 0;
    read_mouse_vel(now, hz, x, y, vx, vy, cx, cy);
    h.lead = tracker.predict(amount * .01, s.pose.pitch, double(x) - double(mx), double(y) - double(my),
                             vx, vy, std::max(cx, cy));
    if (h.turned() && !return_rotation(out, s.pose, h.lead)) h.lead = {};
}

void observe(void* component, float dt, void* out) {
    original(component, dt, out);
    if (!s2cam::armed.load(std::memory_order_relaxed)) return;
    const auto ahead = s2ahead::percent.load(std::memory_order_relaxed);
    if (!ahead || !out) return;
    const bool pvr_on = s2cam::pvr_active.load(std::memory_order_relaxed);
    if (pvr_on) {
        const auto frame = s2ahead::marker.load(std::memory_order_acquire);
        if (!frame || s2ahead::observed_token.load(std::memory_order_relaxed) == uint32_t(frame)) return;
    }
    s2cam::Sample s{};
    s.time = qpc_now();
    if (!safe_read(out, &s.pose, 52) || !s.pose.valid()) return;
    if (pvr_on) observe_pvr_view(component, s);
    else predict_view(component, out, s);
}

// Check the Win64 this and DesiredView argument moves at instruction boundaries.
bool arguments(const unsigned char* entry, size_t bytes) {
    unsigned char buf[176]{};
    const size_t len = std::min<size_t>(bytes, 144);
    if (!safe_read(entry, buf, len)) return false;
    bool self = false, output = false;
    for (size_t i = 0; i < len;) {
        hde64s h{};
        auto p = buf + i;
        const unsigned n = hde64_disasm(p, &h);
        if (!n || (h.flags & F_ERROR) || i + n > len || h.opcode == 0xc3 || h.opcode == 0xe9 ||
            h.opcode == 0xeb || h.opcode == 0xe8 || h.opcode == 0xff) return false;
        if (n == 3) {
            self |= (p[0] == 0x48 && ((p[1] == 0x8b && p[2] == 0xf1) || (p[1] == 0x89 && p[2] == 0xce)));
            output |= (p[0] == 0x49 && p[1] == 0x8b && p[2] == 0xd8) ||
                      (p[0] == 0x4c && p[1] == 0x89 && p[2] == 0xc3);
        }
        if (self && output) return true;
        i += n;
    }
    return false;
}

// Check ProcessViewRotation prologue moves: r9->rbx (OutDeltaRot), r8->rsi (OutViewRotation), rcx->rdi (this).
bool pvr_arguments(const unsigned char* entry, size_t bytes) {
    unsigned char buf[96]{};
    const size_t len = std::min<size_t>(bytes, 64);
    if (!safe_read(entry, buf, len)) return false;
    bool self = false, view = false, delta = false;
    for (size_t i = 0; i < len;) {
        hde64s h{};
        auto p = buf + i;
        const unsigned n = hde64_disasm(p, &h);
        if (!n || (h.flags & F_ERROR) || i + n > len || h.opcode == 0xc3 || h.opcode == 0xe9 ||
            h.opcode == 0xeb || h.opcode == 0xe8 || h.opcode == 0xff) return false;
        if (n == 3) {
            self |= (p[0] == 0x48 && ((p[1] == 0x89 && p[2] == 0xcf) || (p[1] == 0x8b && p[2] == 0xf9)));
            view |= (p[0] == 0x4c && p[1] == 0x89 && p[2] == 0xc6) ||
                    (p[0] == 0x49 && p[1] == 0x8b && p[2] == 0xf0);
            delta |= (p[0] == 0x4c && p[1] == 0x89 && p[2] == 0xcb) ||
                     (p[0] == 0x49 && p[1] == 0x8b && p[2] == 0xd9);
        }
        if (self && view && delta) return true;
        i += n;
    }
    return false;
}

unsigned locate() {
    using namespace s2cam;
    auto base = reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    if (!base || !g_mh_ready) return Failed;
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!safe_read(base, &dos, sizeof(dos)) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew <= 0 || dos.e_lfanew > 0x100000 ||
        !safe_read(base + dos.e_lfanew, &nt, sizeof(nt)) || nt.Signature != IMAGE_NT_SIGNATURE ||
        nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 || nt.FileHeader.NumberOfSections > 96) return Unsupported;
    auto table = base + dos.e_lfanew + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    const auto size = nt.OptionalHeader.SizeOfImage;
    logf(Log::info, "STALKER2 camera build %08X size %08X", unsigned(nt.FileHeader.TimeDateStamp), unsigned(size));
    unsigned char* hit = nullptr;
    unsigned char* pvr_hit = nullptr;
    bool pvr_ambiguous = false;
    unsigned char buf[16384 + 48];
    for (unsigned j = 0; j < nt.FileHeader.NumberOfSections; ++j) {
        IMAGE_SECTION_HEADER sec{};
        if (!safe_read(table + j * sizeof(sec), &sec, sizeof(sec))) return Unsupported;
        if (std::memcmp(sec.Name, ".text\0", 6) || !(sec.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        const size_t length = sec.Misc.VirtualSize;
        if (sec.VirtualAddress >= size || length > size - sec.VirtualAddress) return Unsupported;
        auto start = base + sec.VirtualAddress;
        for (size_t off = 0; off + 48 <= length; off += 16384) {
            const size_t n = std::min<size_t>(length - off, sizeof(buf));
            if (!safe_read(start + off, buf, n)) return Unsupported;
            for (size_t i = 0; i < 16384 && i + 48 <= n; ++i) {
                if (buf[i] == 0xf6 && writer(buf + i)) {
                    if (hit) return Ambiguous;
                    hit = start + off + i;
                } else if (buf[i] == 0xf2 && pvr_add(buf + i)) {
                    if (pvr_hit) pvr_ambiguous = true;
                    else pvr_hit = start + off + i;
                }
            }
        }
    }
    if (!hit) return Absent;
    DWORD64 image = 0;
    const auto f = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(hit), &image, nullptr);
    if (!f || image != reinterpret_cast<DWORD64>(base) || f->EndAddress > size ||
        f->BeginAddress >= f->EndAddress || hit < base + f->BeginAddress ||
        hit + 48 > base + f->EndAddress || f->EndAddress - f->BeginAddress > 0x4000) return Unsupported;
    auto target = base + f->BeginAddress;
    if (!arguments(target, size_t(hit - target))) return Unsupported;
    if (MH_CreateHook(target, reinterpret_cast<void*>(&observe), reinterpret_cast<void**>(&original)) != MH_OK)
        return Failed;
    if (MH_EnableHook(target) != MH_OK) { MH_RemoveHook(target); return Failed; }

    // Hook APlayerCameraManager::ProcessViewRotation if uniquely verified.
    if (pvr_hit && !pvr_ambiguous) {
        DWORD64 pvr_img = 0;
        const auto pf = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(pvr_hit), &pvr_img, nullptr);
        if (pf && pvr_img == reinterpret_cast<DWORD64>(base) && pf->EndAddress <= size &&
            pf->BeginAddress < pf->EndAddress && pvr_hit >= base + pf->BeginAddress &&
            pvr_hit + 36 <= base + pf->EndAddress && pf->EndAddress - pf->BeginAddress <= 0x1000) {
            auto pvr_target = base + pf->BeginAddress;
            if (pvr_arguments(pvr_target, size_t(pvr_hit - pvr_target)) &&
                MH_CreateHook(pvr_target, reinterpret_cast<void*>(&hook_pvr), reinterpret_cast<void**>(&original_pvr)) == MH_OK) {
                if (MH_EnableHook(pvr_target) == MH_OK) {
                    s2cam::pvr_active.store(true, std::memory_order_release);
                    logf(Log::info, "STALKER2 ProcessViewRotation hooked at RVA 0x%X (size %u)",
                         unsigned(pf->BeginAddress), unsigned(pf->EndAddress - pf->BeginAddress));
                } else {
                    MH_RemoveHook(pvr_target);
                }
            }
        }
    }
    return Listening;
}

void poll_camera() {
    if (!s2cam::armed.load() || s2cam::state.load() != s2cam::Idle) return;
    static std::once_flag once;
    std::call_once(once, [] {
        static constexpr const char* kNames[] = {
            "idle", "absent", "ambiguous", "unsupported", "failed", "ready"
        };
        const auto result = locate();
        s2cam::state.store(result);
        logf(Log::info, "STALKER2 camera: %s (PVR=%d)",
             result < 6 ? kNames[result] : "unknown", int(s2cam::pvr_active.load()));
    });
}
}
