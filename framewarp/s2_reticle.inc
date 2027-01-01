// S.T.A.L.K.E.R. 2 (UE5) ADS reticle & laser protection.
// Redirects post-upscale separate-translucency draws (reticles, sniper stadia, laser beams)
// into offscreen R16G16B16A16_FLOAT layers composited unwarped via cp_holo.
// Other games require explicit startup capture and a nonempty shader allowlist.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwctype>
#include <mutex>
#include <string>
#include <unordered_map>

namespace r2w::s2_reticle {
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
static std::atomic<bool> g_protect{false};

static inline bool active() {
    return !t_own_commands && g_protect.load(std::memory_order_relaxed);
}

static bool generic_capture=false;
static FWAdapter rules{};
// Evidence since the last rule change. A missing match is inconclusive while
// the game is still loading pipelines or the player hasn't used a sight yet.
static std::atomic<bool> seen_candidate{false};
static uint64_t rule_generation=0;
static std::atomic<bool> exact_size{false};
struct PsoMeta {
    uint64_t hash=0;
    bool accepted=false;
    uint8_t blend=0; // 1 additive, 2 alpha, 4 transmittance
};

static bool accepts(const PsoMeta& m) {
    return fw_rules::translucent(rules,m.hash,m.blend,generic_capture);
}
static std::mutex g_pso_lock;
static std::unordered_map<U, PsoMeta> g_psos;
// Cheap negative lookup for bind_pipeline. Bits are never cleared on destroy so
// handle reuse can only cause a metadata lookup, never a false shader match.
static std::atomic<U> g_candidate_bits[256]{};
static unsigned pso_bucket(U handle) { return unsigned((handle * 0x9e3779b97f4a7c15ull) >> 50); }

// D3D12 serializes recording per command list, not across lists. Keep hot
// state on a thread-local cache pointing into g_cmds (std::unordered_map
// guarantees pointer stability across rehash; destroy invalidates TLS caches).
struct CmdState {
    U pipe = 0;
    resource_view rt0{};
    D3D12_CPU_DESCRIPTOR_HANDLE colors[8]{};
    D3D12_CPU_DESCRIPTOR_HANDLE depth{};
    uint32_t rt_count = 0;
    uint32_t w = 0, h = 0;
    uint32_t token = 0;
    unsigned mode = 0;
    uint8_t blend = 0;
    uint8_t target_checked = 0; // 0 = unchecked, 1 = rejected, 2 = matched
    bool pipe_accepted = false;
};

static std::mutex g_cmd_lock;
static std::unordered_map<U, CmdState> g_cmds;
static std::atomic<unsigned> g_cmd_lifetime{1}, g_cmd_epoch{1};

static CmdState& cmd_state(command_list* cmd) {
    struct Cache { U key = 0; unsigned epoch = 0; CmdState* state = nullptr; };
    static thread_local Cache local[8];
    const U key = reinterpret_cast<U>(cmd);
    auto& hit = local[(key >> 5) & 7];
    const unsigned life = g_cmd_lifetime.load(std::memory_order_acquire);
    if (hit.key != key || hit.epoch != life) {
        std::lock_guard<std::mutex> lk(g_cmd_lock);
        hit = {key, life, &g_cmds[key]};
    }
    auto& st = *hit.state;
    const unsigned mode = g_cmd_epoch.load(std::memory_order_relaxed);
    if (st.mode != mode) {
        st = {};
        st.mode = mode;
    }
    return st;
}

static void on_init_pipeline(device* dev, pipeline_layout, uint32_t count,
                             const pipeline_subobject* sub, pipeline pipe) {
    if (!installed || !pipe.handle || !dev || dev->get_api() != device_api::d3d12) return;
    PsoMeta m{};
    const shader_desc* ps=nullptr;
    bool depth_write=true;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& s = sub[i];
        if (!s.data || !s.count) continue;
        if (s.type == pipeline_subobject_type::pixel_shader) {
            ps=static_cast<const shader_desc*>(s.data);
        } else if (s.type == pipeline_subobject_type::blend_state) {
            const auto* b = static_cast<const blend_desc*>(s.data);
            const bool additive=b->color_blend_op[0]==blend_op::add &&
                                b->dest_color_blend_factor[0]==blend_factor::one;
            m.blend=!b->blend_enable[0] ? 0 : additive ? 1 :
                    b->source_alpha_blend_factor[0]==blend_factor::zero ? 4 : 2;
        } else if (s.type == pipeline_subobject_type::depth_stencil_state) {
            const auto* ds = static_cast<const depth_stencil_desc*>(s.data);
            depth_write = ds->depth_write_mask;
        }
    }
    if (!ps || !m.blend || depth_write) return;
    m.hash=cp_sight::hash_bytes(ps->code,ps->code_size);
    std::lock_guard<std::mutex> lk(g_pso_lock);
    m.accepted=accepts(m);
    g_psos[pipe.handle] = m;
    if (m.accepted) {
        seen_candidate.store(true, std::memory_order_relaxed);
        const auto b = pso_bucket(pipe.handle);
        g_candidate_bits[b >> 6].fetch_or(U(1) << (b & 63), std::memory_order_release);
    }
}

static void on_destroy_pipeline(device*, pipeline pipe) {
    if (!installed || !pipe.handle) return;
    std::lock_guard<std::mutex> lk(g_pso_lock);
    g_psos.erase(pipe.handle);
}

static void on_bind_pipeline(command_list* cmd, pipeline_stage stage, pipeline pipe) {
    if (!active() || !cmd) return;
    if (!(unsigned(stage) & 0x100088u)) return;
    auto& st = cmd_state(cmd);
    st.pipe = pipe.handle;
    st.pipe_accepted = false;
    st.blend = 0;
    if (!pipe.handle) return;
    const auto b = pso_bucket(pipe.handle);
    if (!(g_candidate_bits[b >> 6].load(std::memory_order_acquire) & (U(1) << (b & 63)))) return;
    std::lock_guard<std::mutex> lk(g_pso_lock);
    auto it = g_psos.find(pipe.handle);
    if (it != g_psos.end() && it->second.accepted) {
        st.pipe_accepted = true;
        st.blend = it->second.blend;
    }
}

static void on_bind_rts(command_list* cmd, uint32_t n, const resource_view* rts, resource_view ds) {
    if (!active() || !cmd) return;
    auto& st = cmd_state(cmd);
    st.rt_count = 0;
    st.target_checked = 0;
    if (!rts || !n || n > 8 || !rts[0].handle || !ds.handle) return;
    st.rt0 = rts[0];
    st.rt_count = n;
    for (uint32_t i = 0; i < n; ++i) st.colors[i].ptr = rts[i].handle;
    st.depth.ptr = ds.handle;
}

static bool on_begin_pass(command_list* cmd, uint32_t, const render_pass_render_target_desc*,
                          const render_pass_depth_stencil_desc*, render_pass_flags) {
    if (active() && cmd) {
        auto& st = cmd_state(cmd);
        st.rt_count = 0;
        st.target_checked = 0;
    }
    return false;
}

static bool on_end_pass(command_list* cmd) {
    if (active() && cmd) {
        auto& st = cmd_state(cmd);
        st.rt_count = 0;
        st.target_checked = 0;
    }
    return false;
}

static void on_reset_cmd(command_list* cmd) {
    if (!active() || !cmd) return;
    auto& st = cmd_state(cmd);
    const unsigned mode = st.mode;
    st = {};
    st.mode = mode;
}

static void on_destroy_cmd(command_list* cmd) {
    if (!installed || !cmd) return;
    std::lock_guard<std::mutex> lk(g_cmd_lock);
    if (g_cmds.erase(reinterpret_cast<U>(cmd))) g_cmd_lifetime.fetch_add(1, std::memory_order_release);
}

static void on_execute_cmd(command_queue*, command_list* cmd) {
    if (!t_own_commands && cmd && cp_holo::pending.load(std::memory_order_relaxed))
        cp_holo::submitted(cmd->get_native());
}

static bool redirect_draw(command_list* cmd, const CmdState& cs, uint8_t blend,
                          uint32_t token, uint32_t verts, uint32_t instances,
                          uint32_t first, int32_t base, uint32_t first_instance, bool indexed) {
    if (!cp_holo::live() || !g_settings.enabled || g_settings.present_mode) return false;
    for (uint32_t i = 0; i < cs.rt_count; ++i)
        if (!cs.colors[i].ptr) return false;

    auto* dev = reinterpret_cast<ID3D12Device*>(cmd->get_device()->get_native());
    auto* list = reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
    if (!dev || !list || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return false;

    const bool additive = blend == 1;
    const bool transmittance = blend == 4;
    const unsigned plane = additive ? 0u : 1u;
    auto layer = cp_holo::appendLayer(plane, token, cmd->get_native(), cs.w, cs.h, additive, transmittance);
    const bool append = bool(layer);
    if (!layer) layer = cp_holo::reserve(dev, plane, token, cs.w, cs.h, cmd->get_native(), additive, transmittance);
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
    return true;
}

static bool handle_draw(command_list* cmd, uint32_t verts, uint32_t instances,
                        uint32_t first, int32_t base, uint32_t first_instance, bool indexed) {
    if (!active() || !cmd) return false;
    auto& cs = cmd_state(cmd);
    if (!cs.pipe_accepted || !cs.rt_count || cs.target_checked == 1) return false;
    if (cs.target_checked == 0) {
        cs.target_checked = 1;
        const uint64_t out = cp_holo::outputSize.load(std::memory_order_relaxed);
        auto* dev = out ? cmd->get_device() : nullptr;
        const resource res = dev ? dev->get_resource_from_view(cs.rt0) : resource{0};
        if (!res.handle) return false;
        const resource_desc rd = dev->get_resource_desc(res);
        if (uint32_t(rd.texture.format) != 10u || rd.texture.samples > 1) return false;
        const uint32_t ow = uint32_t(out >> 32), oh = uint32_t(out & 0xFFFFFFFFu);
        if (rd.texture.width < ow || rd.texture.height < oh) return false;
        if (exact_size.load(std::memory_order_relaxed) && (rd.texture.width != ow || rd.texture.height != oh)) return false;
        cs.w = rd.texture.width;
        cs.h = rd.texture.height;
        cs.target_checked = 2;
        // Latch frame ownership on first post-upscale SeparateTranslucency draw (after begin(N)),
        // not at Reset() when pooled command lists may be reset before begin(N). Never relabel.
        if (!cs.token) cs.token = s2ahead::render_frames.capture();
    }
    // Do not relabel an older recording with a newer worker's marker.
    if (!s2ahead::render_frames.owns(cs.token)) return false;
    return redirect_draw(cmd, cs, cs.blend, cs.token, verts, instances, first, base, first_instance, indexed);
}

static bool on_draw(command_list* cmd, uint32_t v, uint32_t inst, uint32_t first, uint32_t first_inst) {
    return handle_draw(cmd, v, inst, first, 0, first_inst, false);
}

static bool on_draw_indexed(command_list* cmd, uint32_t idx, uint32_t inst, uint32_t first, int32_t base, uint32_t first_inst) {
    return handle_draw(cmd, idx, inst, first, base, first_inst, true);
}

static void tick() {
    if (!installed) return;
    fw_live::Lease api;
    if (rule_generation!=fw_live::engine_generation) {
        const auto next=fw_live::rules(api,generic_capture ? FW_GENERIC : FW_STALKER);
        std::lock_guard<std::mutex> guard(g_pso_lock);
        rule_generation=fw_live::engine_generation;
        if (next.blend_mask!=rules.blend_mask || next.exact_size!=rules.exact_size ||
            std::memcmp(next.translucent,rules.translucent,sizeof(rules.translucent))) {
            rules=next;
            seen_candidate.store(false,std::memory_order_relaxed);
            exact_size.store(rules.exact_size!=0);
            for (auto& bits : g_candidate_bits) bits.store(0, std::memory_order_relaxed);
            for (auto& entry:g_psos) {
                entry.second.accepted=accepts(entry.second);
                if (entry.second.accepted) {
                    seen_candidate.store(true,std::memory_order_relaxed);
                    const auto b = pso_bucket(entry.first);
                    g_candidate_bits[b >> 6].fetch_or(U(1) << (b & 63), std::memory_order_release);
                }
            }
            ++g_cmd_epoch;
        }
    }
    const bool requested=generic_capture ? g_settings.live_capture && fw_rules::has_hashes(rules) :
                                              g_settings.s2_enhancements && g_settings.s2_reticle;
    const bool on = requested && rules.blend_mask &&
        g_settings.enabled && !g_settings.present_mode &&
        !g_scope_zoom_paused.load(std::memory_order_relaxed);
    const bool prev = g_protect.exchange(on, std::memory_order_release);
    if (prev != on) {
        s2ahead::render_frames.enable(on);
        g_cmd_epoch.fetch_add(1, std::memory_order_relaxed);
    }
    const int nits = std::clamp(g_settings.s2_reticle_nits, 0, 2000);
    cp_holo::genericNits.store(nits, std::memory_order_relaxed);
    if (cp_holo::genericMode.load(std::memory_order_relaxed) != on ||
        cp_holo::enabled.load(std::memory_order_relaxed) != on) {
        cp_holo::heartbeat = 0;
        cp_holo::genericMode.store(on, std::memory_order_release);
        cp_holo::enabled.store(on, std::memory_order_release);
    }
}

static void events(bool add) {
    if (add) {
        generic_capture=!is_stalker2() && !cp_engine::is_cyberpunk() && live_capture_at_startup();
        installed=is_stalker2() || generic_capture;
    }
    if (!installed) return;
    if (!add) {
        g_protect.store(false, std::memory_order_release);
        s2ahead::render_frames.enable(false);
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

}  // namespace r2w::s2_reticle
