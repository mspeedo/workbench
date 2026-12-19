// On-demand Cyberpunk 2077 diagnostic probe (only runs when explicitly triggered from the UI).
// Writes CP2077_Probe.txt next to Cyberpunk2077.exe with:
//   1. PE build info & active cp_engine hook RVAs
//   2. Live 4-plane ERenderingPlane snapshots (planes 0..3) during gameplay
//   3. Machine-code hex dumps of plane_cameras, set_frame_camera, and call sites to them & camera_update
//   4. Bounds-checked MSVC x64 RTTI/vtable scan for Mappin / WorldWidget / ink / Sight / Camera classes
#pragma once
#include "cp_engine_math.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace r2w::cp_engine::probe {

struct PlaneFrameSnap {
    bool valid = false;
    bool has_other_cam = false;
    int match_kind = 0;  // 0=none, 1=matched non-led, 2=matched led FP
    double lead_yaw_deg = 0.0;
    double lead_pitch_deg = 0.0;
    double own_q[4] = {};
    double drawn_q[4] = {};
    uint8_t raw[4][128] = {};
    float quat[4][4] = {};
    float fov[4] = {};
    float aspect[4] = {};
    float zoom[4] = {};
    float near_p[4] = {};
    float far_p[4] = {};
    float extra[4][2] = {};
    uint8_t flags[4] = {};
};

struct HookAddrs {
    uint8_t* set_frame_camera = nullptr;
    uint8_t* look_turn = nullptr;
    uint8_t* plane_cameras = nullptr;
    uint8_t* camera_update = nullptr;
};

struct SectionRange {
    uint32_t va = 0;
    uint32_t size = 0;
    uint32_t chars = 0;
};

inline bool contains_icase(const char* haystack, const char* needle) {
    if (!haystack || !needle || !*needle) return false;
    const size_t nlen = std::strlen(needle);
    for (const char* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               std::tolower(static_cast<unsigned char>(p[i])) ==
                   std::tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == nlen) return true;
    }
    return false;
}

inline bool in_ranges(const std::vector<SectionRange>& ranges, uint32_t rva, uint32_t bytes) {
    for (const auto& s : ranges) {
        if (rva >= s.va && rva + bytes <= s.va + s.size && rva + bytes >= rva) return true;
    }
    return false;
}

inline void dump_hex(std::FILE* fp, const uint8_t* ptr, uint64_t rva, size_t len) {
    for (size_t off = 0; off < len; off += 16) {
        std::fprintf(fp, "  +0x%08llX:", static_cast<unsigned long long>(rva + off));
        const size_t n = std::min<size_t>(16, len - off);
        for (size_t i = 0; i < n; ++i) std::fprintf(fp, " %02X", ptr[off + i]);
        std::fprintf(fp, "\n");
    }
}

inline void dump_callers(std::FILE* fp, const uint8_t* base, const std::vector<SectionRange>& exec_secs,
                         const char* label, const uint8_t* target, int max_callers, int pre_bytes, int post_bytes) {
    if (!target) {
        std::fprintf(fp, "\n[%s callers]: target not found\n", label);
        return;
    }
    const uint64_t target_rva = static_cast<uint64_t>(target - base);
    std::fprintf(fp, "\n[%s callers] (target +0x%08llX):\n", label, static_cast<unsigned long long>(target_rva));
    int found = 0;
    for (const auto& s : exec_secs) {
        if (s.size < 5) continue;
        const uint8_t* const begin = base + s.va;
        const uint8_t* const end = begin + s.size - 5;
        for (const uint8_t* p = begin; p <= end; ++p) {
            if (*p != 0xE8) continue;
            int32_t rel = 0;
            std::memcpy(&rel, p + 1, 4);
            const int64_t dst = int64_t(p - base) + 5 + int64_t(rel);
            if (dst != int64_t(target_rva)) continue;
            ++found;
            if (found <= max_callers) {
                const uint64_t call_rva = static_cast<uint64_t>(p - base);
                const uint32_t off_in_sec = static_cast<uint32_t>(call_rva - s.va);
                const uint32_t before = std::min<uint32_t>(off_in_sec, static_cast<uint32_t>(pre_bytes));
                const uint32_t after = std::min<uint32_t>(s.size - off_in_sec, static_cast<uint32_t>(post_bytes));
                std::fprintf(fp, " Caller #%d at +0x%08llX:\n", found, static_cast<unsigned long long>(call_rva));
                dump_hex(fp, p - before, call_rva - before, before + after);
            }
        }
    }
    std::fprintf(fp, " Total callers found: %d\n", found);
}

inline void dump_rtti(std::FILE* fp, const uint8_t* base, uint32_t image_size,
                      const std::vector<SectionRange>& exec_secs, const std::vector<SectionRange>& data_secs) {
    struct RttiCol {
        uint32_t sig;
        uint32_t offset;
        uint32_t cd_offset;
        uint32_t type_desc_rva;
        uint32_t class_desc_rva;
        uint32_t self_rva;
    };
    struct Hit {
        uint32_t vtable_rva = 0;
        uint32_t col_offset = 0;
        std::string name;
        std::vector<uint32_t> methods;
    };
    static constexpr const char* kKeys[] = {
        "Mappin", "WorldWidget", "inkWorld", "inkHud", "inkLayer", "inkSystem", "inkRenderer",
        "Crosshair", "Reticle", "WeaponScope", "Sight", "Optic", "RenderingPlane", "RenderPlane",
        "CameraSystem", "FPPCamera", "TPPCamera", "RenderFrame", "HudManager", "UIWorld",
    };
    static constexpr const char* kDumpKeys[] = {
        "Mappin", "WorldWidget", "inkWorldLayer", "inkHud", "Crosshair", "Reticle", "CameraSystem",
    };

    const uintptr_t img_lo = reinterpret_cast<uintptr_t>(base);
    const uintptr_t img_hi = img_lo + image_size;
    std::vector<Hit> hits;
    hits.reserve(256);

    for (const auto& s : data_secs) {
        if (s.size < 16) continue;
        const uint32_t limit = s.va + s.size - 16;
        for (uint32_t rva = (s.va + 7u) & ~7u; rva <= limit; rva += 8) {
            uintptr_t col_ptr = 0;
            uintptr_t fn0_ptr = 0;
            std::memcpy(&col_ptr, base + rva, sizeof(col_ptr));
            std::memcpy(&fn0_ptr, base + rva + 8, sizeof(fn0_ptr));
            if (col_ptr < img_lo || col_ptr + sizeof(RttiCol) > img_hi) continue;
            if (fn0_ptr < img_lo || fn0_ptr >= img_hi) continue;

            const uint32_t col_rva = static_cast<uint32_t>(col_ptr - img_lo);
            const uint32_t fn0_rva = static_cast<uint32_t>(fn0_ptr - img_lo);
            if (!in_ranges(data_secs, col_rva, sizeof(RttiCol))) continue;
            if (!in_ranges(exec_secs, fn0_rva, 4)) continue;

            RttiCol col{};
            std::memcpy(&col, base + col_rva, sizeof(col));
            if (col.sig != 1u || col.self_rva != col_rva) continue;
            if (!in_ranges(data_secs, col.type_desc_rva, 24)) continue;

            const char* raw_name = reinterpret_cast<const char*>(base + col.type_desc_rva + 16);
            // Bound string scan strictly inside the data section.
            char name_buf[256]{};
            size_t len = 0;
            while (len < sizeof(name_buf) - 1 &&
                   in_ranges(data_secs, col.type_desc_rva + 16 + static_cast<uint32_t>(len), 1)) {
                const char c = raw_name[len];
                if (c == '\0') break;
                if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) {
                    len = 0;
                    break;
                }
                name_buf[len++] = c;
            }
            if (len < 6 || name_buf[0] != '.' || name_buf[1] != '?' || name_buf[2] != 'A') continue;

            bool matched = false;
            for (const char* k : kKeys) {
                if (contains_icase(name_buf, k)) {
                    matched = true;
                    break;
                }
            }
            if (!matched) continue;

            Hit h;
            h.vtable_rva = rva + 8;
            h.col_offset = col.offset;
            h.name = name_buf;
            for (uint32_t m = 0; m < 20; ++m) {
                const uint32_t slot_rva = h.vtable_rva + m * 8;
                if (!in_ranges(data_secs, slot_rva, 8)) break;
                uintptr_t fn_ptr = 0;
                std::memcpy(&fn_ptr, base + slot_rva, sizeof(fn_ptr));
                if (fn_ptr < img_lo || fn_ptr >= img_hi) break;
                const uint32_t fn_rva = static_cast<uint32_t>(fn_ptr - img_lo);
                if (!in_ranges(exec_secs, fn_rva, 4)) break;
                h.methods.push_back(fn_rva);
            }
            hits.push_back(std::move(h));
            if (hits.size() >= 300) break;
        }
        if (hits.size() >= 300) break;
    }

    std::fprintf(fp, "\n[MSVC RTTI Vtables] (%zu matched):\n", hits.size());
    int dumped_methods = 0;
    for (const auto& h : hits) {
        std::fprintf(fp, " vtable +0x%08X (off 0x%X) %s [%zu methods]:",
                     h.vtable_rva, h.col_offset, h.name.c_str(), h.methods.size());
        for (size_t i = 0; i < h.methods.size() && i < 12; ++i)
            std::fprintf(fp, " +0x%X", h.methods[i]);
        std::fprintf(fp, "\n");
    }

    std::fprintf(fp, "\n[Key Vtable Method Bytes] (first 64 bytes each):\n");
    std::vector<uint32_t> seen_rvas;
    for (const auto& h : hits) {
        if (dumped_methods >= 96) break;
        bool want = false;
        for (const char* k : kDumpKeys) {
            if (contains_icase(h.name.c_str(), k)) {
                want = true;
                break;
            }
        }
        if (!want) continue;
        for (size_t i = 0; i < h.methods.size() && i < 8 && dumped_methods < 96; ++i) {
            const uint32_t fn_rva = h.methods[i];
            if (std::find(seen_rvas.begin(), seen_rvas.end(), fn_rva) != seen_rvas.end()) continue;
            if (!in_ranges(exec_secs, fn_rva, 64)) continue;
            seen_rvas.push_back(fn_rva);
            std::fprintf(fp, " %s[%zu] at +0x%08X:\n", h.name.c_str(), i, fn_rva);
            dump_hex(fp, base + fn_rva, fn_rva, 64);
            ++dumped_methods;
        }
    }
}

inline std::wstring probe_output_path() {
    wchar_t path[MAX_PATH * 2]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return L"CP2077_Probe.txt";
    std::wstring s(path, n);
    const size_t slash = s.find_last_of(L"\\/");
    if (slash != std::wstring::npos) s.resize(slash + 1);
    return s + L"CP2077_Probe.txt";
}

inline double angle_deg_between(const double q1[4], const double q2[4]) {
    const cp_math::Axes a = cp_math::axes_from_quat(q1);
    const cp_math::Axes b = cp_math::axes_from_quat(q2);
    const double d = std::clamp(cp_math::dot(a.fwd, b.fwd), -1.0, 1.0);
    return std::acos(d) * (180.0 / 3.14159265358979323846);
}

inline bool write_report(const HookAddrs& hooks, const PlaneFrameSnap snaps[3], int snap_count,
                         float draw_ahead, bool gun_still, bool native_look, float near_exclude,
                         const char* cam_mode, float reach_ms) {
    auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    if (!base) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);

    std::vector<SectionRange> exec_secs, data_secs;
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if ((sec->Characteristics & IMAGE_SCN_MEM_DISCARDABLE) != 0 || sec->Misc.VirtualSize == 0) continue;
        SectionRange r{sec->VirtualAddress, sec->Misc.VirtualSize, sec->Characteristics};
        if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0)
            exec_secs.push_back(r);
        else if ((sec->Characteristics & IMAGE_SCN_MEM_READ) != 0)
            data_secs.push_back(r);
    }

    const std::wstring out_path = probe_output_path();
    std::FILE* fp = _wfopen(out_path.c_str(), L"w");
    if (!fp) return false;

    std::fprintf(fp, "=== CP2077 FrameWarp Diagnostic Probe ===\n");
    std::fprintf(fp, "PE TimeDateStamp: 0x%08X | SizeOfImage: 0x%08X | Base: 0x%llX\n",
                 unsigned(nt->FileHeader.TimeDateStamp), unsigned(nt->OptionalHeader.SizeOfImage),
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(base)));
    std::fprintf(fp, "Settings: DrawAhead=%.0f%% | GunStill=%d | NativeLook=%d | NearExclude=%.2fm | CamMode=%s | Reach=%.2fms\n",
                 double(draw_ahead) * 100.0, int(gun_still), int(native_look), double(near_exclude),
                 cam_mode ? cam_mode : "?", double(reach_ms));
    const auto rva_of = [&](const uint8_t* p) -> unsigned long long {
        return p ? static_cast<unsigned long long>(p - base) : 0ull;
    };
    std::fprintf(fp, "Hooks: set_frame_camera=+0x%llX | look_turn=+0x%llX | plane_cameras=+0x%llX | camera_update=+0x%llX\n",
                 rva_of(hooks.set_frame_camera), rva_of(hooks.look_turn),
                 rva_of(hooks.plane_cameras), rva_of(hooks.camera_update));

    std::fprintf(fp, "\n[Live ERenderingPlane Snapshots] (%d captured):\n", snap_count);
    for (int f = 0; f < snap_count; ++f) {
        const auto& s = snaps[f];
        std::fprintf(fp, " Frame #%d: match=%d other_cam=%d lead=(%.3f, %.3f) deg\n",
                     f + 1, s.match_kind, int(s.has_other_cam), s.lead_yaw_deg, s.lead_pitch_deg);
        std::fprintf(fp, "   own_q   = (%.6f, %.6f, %.6f, %.6f)\n", s.own_q[0], s.own_q[1], s.own_q[2], s.own_q[3]);
        std::fprintf(fp, "   drawn_q = (%.6f, %.6f, %.6f, %.6f)\n", s.drawn_q[0], s.drawn_q[1], s.drawn_q[2], s.drawn_q[3]);
        for (int p = 0; p < 4; ++p) {
            const double pq[4] = {s.quat[p][0], s.quat[p][1], s.quat[p][2], s.quat[p][3]};
            const double d_own = s.match_kind ? angle_deg_between(pq, s.own_q) : -1.0;
            const double d_drawn = s.match_kind ? angle_deg_between(pq, s.drawn_q) : -1.0;
            std::fprintf(fp, "   plane[%d]: q=(%.5f,%.5f,%.5f,%.5f) dOwn=%.3fdeg dDrawn=%.3fdeg fov=%.2f aspect=%.4f zoom=%.4f near=%.4f far=%.1f flags=0x%02X extra=(%.4f,%.4f)\n",
                         p, double(s.quat[p][0]), double(s.quat[p][1]), double(s.quat[p][2]), double(s.quat[p][3]),
                         d_own, d_drawn, double(s.fov[p]), double(s.aspect[p]), double(s.zoom[p]),
                         double(s.near_p[p]), double(s.far_p[p]), unsigned(s.flags[p]),
                         double(s.extra[p][0]), double(s.extra[p][1]));
            if (f == 0) {
                std::fprintf(fp, "     raw[0..127]:");
                for (int b = 0; b < 128; ++b) {
                    if (b % 32 == 0) std::fprintf(fp, "\n      +%02X:", b);
                    std::fprintf(fp, " %02X", s.raw[p][b]);
                }
                std::fprintf(fp, "\n");
            }
        }
    }

    if (hooks.plane_cameras && in_ranges(exec_secs, static_cast<uint32_t>(hooks.plane_cameras - base), 768)) {
        std::fprintf(fp, "\n[plane_cameras code] (768 bytes at +0x%llX):\n", rva_of(hooks.plane_cameras));
        dump_hex(fp, hooks.plane_cameras, rva_of(hooks.plane_cameras), 768);
    }
    if (hooks.set_frame_camera && in_ranges(exec_secs, static_cast<uint32_t>(hooks.set_frame_camera - base), 256)) {
        std::fprintf(fp, "\n[set_frame_camera code] (256 bytes at +0x%llX):\n", rva_of(hooks.set_frame_camera));
        dump_hex(fp, hooks.set_frame_camera, rva_of(hooks.set_frame_camera), 256);
    }

    dump_callers(fp, base, exec_secs, "set_frame_camera", hooks.set_frame_camera, 6, 64, 96);
    dump_callers(fp, base, exec_secs, "plane_cameras", hooks.plane_cameras, 6, 64, 96);
    dump_callers(fp, base, exec_secs, "camera_update", hooks.camera_update, 16, 48, 48);

    dump_rtti(fp, base, nt->OptionalHeader.SizeOfImage, exec_secs, data_secs);

    std::fclose(fp);
    return true;
}

}  // namespace r2w::cp_engine::probe
