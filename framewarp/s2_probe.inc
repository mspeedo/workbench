// Experimental S.T.A.L.K.E.R. 2 (UE5) ADS reticle & laser protection + D3D12 probe.
// Registers ReShade events only inside Stalker2*.exe; zero per-frame work unless enabled via UI.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwctype>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace r2w::s2_probe {
using namespace reshade::api;
using U = uint64_t;

static bool is_stalker2() {
    static const bool cached = [] {
        wchar_t path[MAX_PATH]{};
        const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (!n || n >= MAX_PATH) return false;
        std::wstring s(path, n);
        for (wchar_t& ch : s) ch = static_cast<wchar_t>(std::towlower(ch));
        return s.find(L"stalker2") != std::wstring::npos;
    }();
    return cached;
}

static bool installed = false;
static std::atomic<int> g_state{0};           // 0=idle, 1=countdown, 2=capturing, 3=done
static std::atomic<bool> g_capturing{false};
static std::atomic<bool> g_protect{false};    // redirect post-upscale reticles/lasers to unwarped overlay
static std::atomic<int> g_nits{400};          // HDR brightness scale for redirected reticles/lasers
static std::atomic<uint32_t> g_hide_mask{0};  // diagnostic draw-skip bitmask
static std::atomic<int64_t> g_due_qpc{0};
static std::atomic<int64_t> g_end_qpc{0};
static std::atomic<uint32_t> g_seq{0};
static std::atomic<uint32_t> g_next_token{1};
static std::atomic<uint64_t> g_redirected{0};
static std::atomic<bool> g_warned_pass{false};

static inline bool active() {
    return !t_own_commands &&
           (g_protect.load(std::memory_order_relaxed) ||
            g_capturing.load(std::memory_order_relaxed) ||
            g_hide_mask.load(std::memory_order_relaxed) != 0);
}

struct PsoMeta {
    U ps_hash = 0;
    U vs_hash = 0;
    uint32_t ps_size = 0;
    uint32_t vs_size = 0;
    bool blend_enable = false;
    uint8_t src_bf = 0;
    uint8_t dst_bf = 0;
    uint8_t blend_op = 0;
    uint8_t src_abf = 0;
    uint8_t dst_abf = 0;
    bool depth_test = true;
    bool depth_write = true;
};

static std::mutex g_pso_lock;
static std::unordered_map<U, PsoMeta> g_psos;

static U hash_bytes(const void* ptr, size_t n) {
    if (!ptr || !n) return 0;
    const auto* p = static_cast<const unsigned char*>(ptr);
    U h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

struct CmdState {
    U pipe = 0;
    resource_view rt0{};
    D3D12_CPU_DESCRIPTOR_HANDLE colors[8]{};
    D3D12_CPU_DESCRIPTOR_HANDLE depth{};
    uint32_t rt_count = 0;
    uint32_t token = 0;
    bool has_ds = false;
    bool in_pass = false;
};

static std::mutex g_cmd_lock;
static std::unordered_map<U, CmdState> g_cmds;

struct BucketKey {
    U ps_hash = 0;
    U vs_hash = 0;
    uint32_t w = 0, h = 0, fmt = 0;
    uint8_t flags = 0;  // bit0=blend, bit1=dtest, bit2=dwrite, bit3=has_ds, bit4=indexed
    uint8_t src_bf = 0, dst_bf = 0;
    bool operator==(const BucketKey& o) const {
        return ps_hash == o.ps_hash && vs_hash == o.vs_hash && w == o.w && h == o.h &&
               fmt == o.fmt && flags == o.flags && src_bf == o.src_bf && dst_bf == o.dst_bf;
    }
};

struct BucketKeyHash {
    size_t operator()(const BucketKey& k) const {
        U h = k.ps_hash ^ (k.vs_hash * 0x9e3779b97f4a7c15ull);
        h ^= (U(k.w) << 32) ^ (U(k.h) << 16) ^ U(k.fmt);
        h ^= (U(k.flags) << 48) ^ (U(k.src_bf) << 40) ^ (U(k.dst_bf) << 24);
        return static_cast<size_t>(h);
    }
};

struct BucketStats {
    uint32_t draws = 0;
    uint32_t min_verts = 0xFFFFFFFFu;
    uint32_t max_verts = 0;
    uint64_t total_verts = 0;
    uint32_t first_seq = 0;
    uint32_t last_seq = 0;
    uint32_t ps_size = 0;
    uint32_t vs_size = 0;
};

struct RtKey {
    uint32_t w = 0, h = 0, fmt = 0;
    bool operator==(const RtKey& o) const { return w == o.w && h == o.h && fmt == o.fmt; }
};
struct RtKeyHash {
    size_t operator()(const RtKey& k) const { return size_t((U(k.w) << 32) ^ (U(k.h) << 16) ^ k.fmt); }
};

static std::mutex g_cap_lock;
static std::unordered_map<BucketKey, BucketStats, BucketKeyHash> g_buckets;
static std::unordered_map<RtKey, uint32_t, RtKeyHash> g_rts;

static void on_init_pipeline(device* dev, pipeline_layout, uint32_t count,
                             const pipeline_subobject* sub, pipeline pipe) {
    if (!installed || !pipe.handle || !dev || dev->get_api() != device_api::d3d12) return;
    PsoMeta m{};
    bool has_ps = false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& s = sub[i];
        if (!s.data || !s.count) continue;
        if (s.type == pipeline_subobject_type::pixel_shader) {
            const auto* sh = static_cast<const shader_desc*>(s.data);
            m.ps_hash = hash_bytes(sh->code, sh->code_size);
            m.ps_size = uint32_t(sh->code_size);
            has_ps = true;
        } else if (s.type == pipeline_subobject_type::vertex_shader) {
            const auto* sh = static_cast<const shader_desc*>(s.data);
            m.vs_hash = hash_bytes(sh->code, sh->code_size);
            m.vs_size = uint32_t(sh->code_size);
        } else if (s.type == pipeline_subobject_type::blend_state) {
            const auto* b = static_cast<const blend_desc*>(s.data);
            m.blend_enable = b->blend_enable[0];
            m.src_bf = uint8_t(b->source_color_blend_factor[0]);
            m.dst_bf = uint8_t(b->dest_color_blend_factor[0]);
            m.blend_op = uint8_t(b->color_blend_op[0]);
            m.src_abf = uint8_t(b->source_alpha_blend_factor[0]);
            m.dst_abf = uint8_t(b->dest_alpha_blend_factor[0]);
        } else if (s.type == pipeline_subobject_type::depth_stencil_state) {
            const auto* ds = static_cast<const depth_stencil_desc*>(s.data);
            m.depth_test = ds->depth_enable;
            m.depth_write = ds->depth_write_mask;
        }
    }
    if (!has_ps) return;
    std::lock_guard<std::mutex> lk(g_pso_lock);
    g_psos[pipe.handle] = m;
}

static void on_destroy_pipeline(device*, pipeline pipe) {
    if (!installed || !pipe.handle) return;
    std::lock_guard<std::mutex> lk(g_pso_lock);
    g_psos.erase(pipe.handle);
}

static void on_bind_pipeline(command_list* cmd, pipeline_stage stage, pipeline pipe) {
    if (!active() || !cmd) return;
    if (!(unsigned(stage) & 0x100088u)) return;
    std::lock_guard<std::mutex> lk(g_cmd_lock);
    g_cmds[U(cmd->get_native())].pipe = pipe.handle;
}

static void on_bind_rts(command_list* cmd, uint32_t n, const resource_view* rts, resource_view ds) {
    if (!active() || !cmd) return;
    std::lock_guard<std::mutex> lk(g_cmd_lock);
    auto& st = g_cmds[U(cmd->get_native())];
    st.in_pass = false;
    st.rt_count = (rts && n > 0 && n <= 8) ? n : 0;
    st.rt0 = (st.rt_count > 0) ? rts[0] : resource_view{0};
    for (uint32_t i = 0; i < st.rt_count; ++i) st.colors[i].ptr = rts[i].handle;
    st.depth.ptr = ds.handle;
    st.has_ds = ds.handle != 0;
}

static bool on_begin_pass(command_list* cmd, uint32_t n, const render_pass_render_target_desc* rts,
                          const render_pass_depth_stencil_desc* ds, render_pass_flags) {
    if (!active() || !cmd) return false;
    std::lock_guard<std::mutex> lk(g_cmd_lock);
    auto& st = g_cmds[U(cmd->get_native())];
    st.in_pass = true;
    st.rt_count = (rts && n > 0 && n <= 8) ? n : 0;
    st.rt0 = (st.rt_count > 0) ? rts[0].view : resource_view{0};
    for (uint32_t i = 0; i < st.rt_count; ++i) st.colors[i].ptr = rts[i].view.handle;
    st.depth.ptr = ds ? ds->view.handle : 0;
    st.has_ds = ds && ds->view.handle != 0;
    return false;
}

static bool on_end_pass(command_list* cmd) {
    if (!active() || !cmd) return false;
    std::lock_guard<std::mutex> lk(g_cmd_lock);
    auto& st = g_cmds[U(cmd->get_native())];
    st.in_pass = false;
    st.rt_count = 0;
    st.rt0 = {0};
    st.depth.ptr = 0;
    st.has_ds = false;
    return false;
}

static void on_reset_cmd(command_list* cmd) {
    if (!active() || !cmd) return;
    std::lock_guard<std::mutex> lk(g_cmd_lock);
    g_cmds.erase(U(cmd->get_native()));
}

static void on_destroy_cmd(command_list* cmd) {
    if (!installed || !cmd) return;
    std::lock_guard<std::mutex> lk(g_cmd_lock);
    g_cmds.erase(U(cmd->get_native()));
}

static void on_execute_cmd(command_queue*, command_list* cmd) {
    if (!t_own_commands && cmd && cp_holo::pending.load(std::memory_order_relaxed))
        cp_holo::submitted(cmd->get_native());
}

static bool is_post_upscale_translucent(const PsoMeta& pm, uint32_t w, uint32_t h, uint32_t fmt, bool has_ds) {
    if (fmt != 10u || !pm.blend_enable || pm.depth_write || !has_ds) return false;
    const uint64_t out = cp_holo::outputSize.load(std::memory_order_relaxed);
    const uint32_t ow = out ? uint32_t(out >> 32) : 3000u;
    const uint32_t oh = out ? uint32_t(out & 0xFFFFFFFFu) : 1200u;
    return w >= ow && h >= oh;
}

static bool match_hide(uint32_t mask, const PsoMeta& pm, uint32_t w, uint32_t h, uint32_t fmt, bool has_ds) {
    if ((mask & (1u << 0)) && pm.ps_hash == 0x58cf82f60658157bull) return true;
    if ((mask & (1u << 1)) && pm.ps_hash == 0xd14248abdc06b0d2ull) return true;
    if ((mask & (1u << 2)) && pm.ps_hash == 0xa763c71b93b84892ull) return true;
    if ((mask & (1u << 3)) && pm.ps_hash == 0x19d039132ba14998ull) return true;
    if ((mask & (1u << 4)) && pm.ps_hash == 0xd03fbe5749533b76ull) return true;
    if ((mask & (1u << 5)) && is_post_upscale_translucent(pm, w, h, fmt, has_ds)) return true;
    return false;
}

static bool redirect_draw(command_list* cmd, const CmdState& cs, const PsoMeta& pm,
                          uint32_t w, uint32_t h, uint32_t token,
                          uint32_t verts, uint32_t instances, uint32_t first, int32_t base,
                          uint32_t first_instance, bool indexed) {
    if (!cp_holo::live() || !g_settings.enabled || g_settings.present_mode) return false;
    if (cs.in_pass) {
        if (!g_warned_pass.exchange(true, std::memory_order_relaxed))
            logf(Log::info, "STALKER2 RETICLE: draw inside native render pass; skipping redirect");
        return false;
    }
    if (!cs.rt_count || cs.rt_count > 8) return false;
    for (uint32_t i = 0; i < cs.rt_count; ++i)
        if (!cs.colors[i].ptr) return false;

    auto* dev = reinterpret_cast<ID3D12Device*>(cmd->get_device()->get_native());
    auto* list = reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
    if (!dev || !list || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;

    const bool additive = pm.blend_op == uint8_t(blend_op::add) && pm.dst_bf == uint8_t(blend_factor::one);
    const bool transmittance = !additive && pm.src_abf == uint8_t(blend_factor::zero);
    const unsigned plane = additive ? 0u : 1u;
    auto layer = cp_holo::appendLayer(plane, token, cmd->get_native(), w, h, additive, transmittance);
    const bool append = bool(layer);
    if (!layer) layer = cp_holo::reserve(dev, plane, token, w, h, cmd->get_native(), additive, transmittance);
    if (!layer) return false;

    D3D12_CPU_DESCRIPTOR_HANDLE out_colors[8]{};
    for (uint32_t i = 0; i < cs.rt_count; ++i) out_colors[i] = cs.colors[i];
    out_colors[0] = layer->heap->GetCPUDescriptorHandleForHeapStart();

    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = layer->texture.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    const float clear[4] = {0.0f, 0.0f, 0.0f, transmittance ? 1.0f : 0.0f};

    list->ResourceBarrier(1, &b);
    if (!append) list->ClearRenderTargetView(out_colors[0], clear, 0, nullptr);
    list->OMSetRenderTargets(cs.rt_count, out_colors, FALSE, cs.depth.ptr ? &cs.depth : nullptr);
    if (indexed) list->DrawIndexedInstanced(verts, instances, first, base, first_instance);
    else list->DrawInstanced(verts, instances, first, first_instance);
    list->OMSetRenderTargets(cs.rt_count, cs.colors, FALSE, cs.depth.ptr ? &cs.depth : nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list->ResourceBarrier(1, &b);
    g_redirected.fetch_add(1, std::memory_order_relaxed);
    return true;
}

static bool handle_draw(command_list* cmd, uint32_t verts, uint32_t instances,
                        uint32_t first, int32_t base, uint32_t first_instance, bool indexed) {
    if (t_own_commands || !cmd) return false;
    const bool prot = g_protect.load(std::memory_order_relaxed);
    const bool cap = g_capturing.load(std::memory_order_relaxed);
    const uint32_t hmask = g_hide_mask.load(std::memory_order_relaxed);
    if (!prot && !cap && !hmask) return false;

    CmdState cs{};
    {
        std::lock_guard<std::mutex> lk(g_cmd_lock);
        auto it = g_cmds.find(U(cmd->get_native()));
        if (it == g_cmds.end() || !it->second.pipe || !it->second.rt0.handle) return false;
        cs = it->second;
    }
    PsoMeta pm{};
    {
        std::lock_guard<std::mutex> lk(g_pso_lock);
        auto it = g_psos.find(cs.pipe);
        if (it == g_psos.end()) return false;
        pm = it->second;
    }
    auto* dev = cmd->get_device();
    if (!dev) return false;
    const resource res = dev->get_resource_from_view(cs.rt0);
    if (!res.handle) return false;
    const resource_desc rd = dev->get_resource_desc(res);
    const uint32_t w = rd.texture.width, h = rd.texture.height, fmt = uint32_t(rd.texture.format);
    if (w < 640 || h < 360) return false;

    if (cap) {
        const uint32_t seq = ++g_seq;
        std::lock_guard<std::mutex> lk(g_cap_lock);
        g_rts[{w, h, fmt}]++;
        if (pm.blend_enable || !pm.depth_write) {
            BucketKey bk{};
            bk.ps_hash = pm.ps_hash;
            bk.vs_hash = pm.vs_hash;
            bk.w = w;
            bk.h = h;
            bk.fmt = fmt;
            bk.flags = uint8_t((pm.blend_enable ? 1u : 0u) | (pm.depth_test ? 2u : 0u) |
                               (pm.depth_write ? 4u : 0u) | (cs.has_ds ? 8u : 0u) | (indexed ? 16u : 0u));
            bk.src_bf = pm.src_bf;
            bk.dst_bf = pm.dst_bf;
            auto& st = g_buckets[bk];
            if (st.draws == 0) {
                st.first_seq = seq;
                st.ps_size = pm.ps_size;
                st.vs_size = pm.vs_size;
            }
            st.draws++;
            st.last_seq = seq;
            st.min_verts = std::min(st.min_verts, verts);
            st.max_verts = std::max(st.max_verts, verts);
            st.total_verts += uint64_t(verts) * std::max(1u, instances);
        }
    }
    if (hmask && match_hide(hmask, pm, w, h, fmt, cs.has_ds)) return true;
    if (prot && rd.texture.samples <= 1 && is_post_upscale_translucent(pm, w, h, fmt, cs.has_ds)) {
        uint32_t tok = cs.token;
        if (!tok) {
            tok = g_next_token.fetch_add(1, std::memory_order_relaxed);
            std::lock_guard<std::mutex> lk(g_cmd_lock);
            auto it = g_cmds.find(U(cmd->get_native()));
            if (it != g_cmds.end()) it->second.token = tok;
        }
        return redirect_draw(cmd, cs, pm, w, h, tok, verts, instances, first, base, first_instance, indexed);
    }
    return false;
}

static bool on_draw(command_list* cmd, uint32_t v, uint32_t inst, uint32_t first, uint32_t first_inst) {
    return handle_draw(cmd, v, inst, first, 0, first_inst, false);
}

static bool on_draw_indexed(command_list* cmd, uint32_t idx, uint32_t inst, uint32_t first, int32_t base, uint32_t first_inst) {
    return handle_draw(cmd, idx, inst, first, base, first_inst, true);
}

static void dump_results() {
    std::vector<std::pair<RtKey, uint32_t>> rts;
    std::vector<std::pair<BucketKey, BucketStats>> rows;
    {
        std::lock_guard<std::mutex> lk(g_cap_lock);
        rts.assign(g_rts.begin(), g_rts.end());
        rows.assign(g_buckets.begin(), g_buckets.end());
        g_rts.clear();
        g_buckets.clear();
    }
    if (!g_protect.load(std::memory_order_relaxed) && !g_hide_mask.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lk(g_cmd_lock);
        g_cmds.clear();
    }
    std::sort(rts.begin(), rts.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second.first_seq < b.second.first_seq; });

    logf(Log::info, "STALKER2 PROBE: === Render targets seen (%zu) ===", rts.size());
    for (size_t i = 0; i < std::min<size_t>(rts.size(), 20); ++i) {
        logf(Log::info, "STALKER2 PROBE: RT %ux%u fmt=%u draws=%u",
             rts[i].first.w, rts[i].first.h, rts[i].first.fmt, rts[i].second);
    }
    logf(Log::info, "STALKER2 PROBE: === Translucent/no-dwrite PSOs (%zu total, showing up to 80) ===", rows.size());
    for (size_t i = 0; i < std::min<size_t>(rows.size(), 80); ++i) {
        const auto& k = rows[i].first;
        const auto& s = rows[i].second;
        logf(Log::info,
             "STALKER2 PROBE: seq=%u..%u PS=0x%016llx(%uB) VS=0x%016llx(%uB) RT=%ux%u fmt=%u "
             "blend=%u(%u,%u) dtest=%u dwrite=%u ds=%u %s draws=%u v=%u..%u tot=%llu",
             s.first_seq, s.last_seq,
             static_cast<unsigned long long>(k.ps_hash), s.ps_size,
             static_cast<unsigned long long>(k.vs_hash), s.vs_size,
             k.w, k.h, k.fmt,
             unsigned(k.flags & 1u), unsigned(k.src_bf), unsigned(k.dst_bf),
             unsigned((k.flags >> 1) & 1u), unsigned((k.flags >> 2) & 1u), unsigned((k.flags >> 3) & 1u),
             (k.flags & 16u) ? "idx" : "non",
             s.draws, s.min_verts, s.max_verts, static_cast<unsigned long long>(s.total_verts));
    }
    logf(Log::info, "STALKER2 PROBE: === End ===");
}

static void request_probe() {
    if (!installed) return;
    g_capturing.store(false, std::memory_order_release);
    g_due_qpc.store(qpc_now() + 4 * qpc_freq(), std::memory_order_relaxed);
    g_state.store(1, std::memory_order_release);
}

static int probe_state() { return g_state.load(std::memory_order_acquire); }
static bool protect_enabled() { return g_protect.load(std::memory_order_relaxed); }
static void set_protect(bool on) {
    const bool prev = g_protect.exchange(on, std::memory_order_release);
    if (prev && !on && !g_capturing.load(std::memory_order_relaxed) && !g_hide_mask.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lk(g_cmd_lock);
        g_cmds.clear();
    }
}
static int reticle_nits() { return g_nits.load(std::memory_order_relaxed); }
static void set_reticle_nits(int n) {
    n = std::clamp(n, 0, 2000);
    g_nits.store(n, std::memory_order_relaxed);
    cp_holo::genericNits.store(n, std::memory_order_relaxed);
}
static uint64_t redirected_draws() { return g_redirected.load(std::memory_order_relaxed); }

static uint32_t hide_mask() { return g_hide_mask.load(std::memory_order_relaxed); }
static void set_hide_mask(uint32_t m) {
    const uint32_t prev = g_hide_mask.exchange(m, std::memory_order_release);
    if (prev != 0 && m == 0 && !g_capturing.load(std::memory_order_relaxed) && !g_protect.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lk(g_cmd_lock);
        g_cmds.clear();
    }
}

static void tick() {
    if (!installed) return;
    const bool want = g_settings.s2_reticle;
    const bool prev = g_protect.exchange(want, std::memory_order_release);
    if (prev && !want && !g_capturing.load(std::memory_order_relaxed) && !g_hide_mask.load(std::memory_order_relaxed)) {
        std::lock_guard<std::mutex> lk(g_cmd_lock);
        g_cmds.clear();
    }
    const int nits = std::clamp(g_settings.s2_reticle_nits, 0, 2000);
    cp_holo::genericNits.store(nits, std::memory_order_relaxed);
    const bool on = want && g_settings.enabled && !g_settings.present_mode;
    if (cp_holo::genericMode.load(std::memory_order_relaxed) != on ||
        cp_holo::enabled.load(std::memory_order_relaxed) != on) {
        cp_holo::heartbeat = 0;
        cp_holo::genericMode.store(on, std::memory_order_release);
        cp_holo::enabled.store(on, std::memory_order_release);
    }

    const int st = g_state.load(std::memory_order_acquire);
    if (st == 1) {
        const int64_t now = qpc_now();
        if (now >= g_due_qpc.load(std::memory_order_relaxed)) {
            {
                std::lock_guard<std::mutex> lk(g_cap_lock);
                g_buckets.clear();
                g_rts.clear();
            }
            if (!g_protect.load(std::memory_order_relaxed) && !g_hide_mask.load(std::memory_order_relaxed)) {
                std::lock_guard<std::mutex> lk(g_cmd_lock);
                g_cmds.clear();
            }
            g_seq.store(0, std::memory_order_relaxed);
            g_end_qpc.store(now + qpc_freq() * 150 / 1000, std::memory_order_relaxed);
            g_capturing.store(true, std::memory_order_release);
            g_state.store(2, std::memory_order_release);
        }
    } else if (st == 2) {
        if (qpc_now() >= g_end_qpc.load(std::memory_order_relaxed)) {
            g_capturing.store(false, std::memory_order_release);
            dump_results();
            g_state.store(3, std::memory_order_release);
        }
    }
}

static void events(bool add) {
    if (add) installed = is_stalker2();
    if (!installed) return;
    if (!add) {
        g_capturing.store(false, std::memory_order_release);
        g_protect.store(false, std::memory_order_release);
        g_hide_mask.store(0, std::memory_order_release);
        g_state.store(0, std::memory_order_release);
        cp_holo::genericMode.store(false, std::memory_order_release);
        cp_holo::enabled.store(false, std::memory_order_release);
    }
#define S2_EVENT(ev, fn) if (add) reshade::register_event<reshade::addon_event::ev>(fn); else reshade::unregister_event<reshade::addon_event::ev>(fn)
    S2_EVENT(init_pipeline, on_init_pipeline);
    S2_EVENT(destroy_pipeline, on_destroy_pipeline);
    S2_EVENT(bind_pipeline, on_bind_pipeline);
    S2_EVENT(bind_render_targets_and_depth_stencil, on_bind_rts);
    S2_EVENT(begin_render_pass, on_begin_pass);
    S2_EVENT(end_render_pass, on_end_pass);
    S2_EVENT(reset_command_list, on_reset_cmd);
    S2_EVENT(destroy_command_list, on_destroy_cmd);
    S2_EVENT(execute_command_list, on_execute_cmd);
    S2_EVENT(draw, on_draw);
    S2_EVENT(draw_indexed, on_draw_indexed);
#undef S2_EVENT
}

}  // namespace r2w::s2_probe
