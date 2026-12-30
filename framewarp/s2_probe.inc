// S.T.A.L.K.E.R. 2 (UE5) ADS reticle & laser protection.
// Redirects post-upscale separate-translucency draws (reticles, sniper stadia, laser beams)
// into offscreen R16G16B16A16_FLOAT layers composited unwarped via cp_holo.
// Registers ReShade events only inside Stalker2*.exe; zero per-frame work unless enabled.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cwctype>
#include <mutex>
#include <string>
#include <unordered_map>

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
static std::atomic<bool> g_protect{false};
static std::atomic<uint32_t> g_next_token{1};
static std::atomic<bool> g_warned_pass{false};

static inline bool active() {
    return !t_own_commands && g_protect.load(std::memory_order_relaxed);
}

struct PsoMeta {
    bool blend_enable = false;
    uint8_t dst_bf = 0;
    uint8_t blend_op = 0;
    uint8_t src_abf = 0;
    bool depth_write = true;
};

static std::mutex g_pso_lock;
static std::unordered_map<U, PsoMeta> g_psos;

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

static void on_init_pipeline(device* dev, pipeline_layout, uint32_t count,
                             const pipeline_subobject* sub, pipeline pipe) {
    if (!installed || !pipe.handle || !dev || dev->get_api() != device_api::d3d12) return;
    PsoMeta m{};
    bool has_ps = false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& s = sub[i];
        if (!s.data || !s.count) continue;
        if (s.type == pipeline_subobject_type::pixel_shader) {
            has_ps = true;
        } else if (s.type == pipeline_subobject_type::blend_state) {
            const auto* b = static_cast<const blend_desc*>(s.data);
            m.blend_enable = b->blend_enable[0];
            m.dst_bf = uint8_t(b->dest_color_blend_factor[0]);
            m.blend_op = uint8_t(b->color_blend_op[0]);
            m.src_abf = uint8_t(b->source_alpha_blend_factor[0]);
        } else if (s.type == pipeline_subobject_type::depth_stencil_state) {
            const auto* ds = static_cast<const depth_stencil_desc*>(s.data);
            m.depth_write = ds->depth_write_mask;
        }
    }
    if (!has_ps || !m.blend_enable || m.depth_write) return;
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
    if (!out) return false;
    const uint32_t ow = uint32_t(out >> 32);
    const uint32_t oh = uint32_t(out & 0xFFFFFFFFu);
    return w >= ow && h >= oh;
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
    return true;
}

static bool handle_draw(command_list* cmd, uint32_t verts, uint32_t instances,
                        uint32_t first, int32_t base, uint32_t first_instance, bool indexed) {
    if (!active() || !cmd) return false;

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
    if (rd.texture.samples > 1) return false;
    const uint32_t w = rd.texture.width, h = rd.texture.height, fmt = uint32_t(rd.texture.format);
    if (!is_post_upscale_translucent(pm, w, h, fmt, cs.has_ds)) return false;

    uint32_t tok = cs.token;
    if (!tok) {
        tok = g_next_token.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lk(g_cmd_lock);
        auto it = g_cmds.find(U(cmd->get_native()));
        if (it != g_cmds.end()) it->second.token = tok;
    }
    return redirect_draw(cmd, cs, pm, w, h, tok, verts, instances, first, base, first_instance, indexed);
}

static bool on_draw(command_list* cmd, uint32_t v, uint32_t inst, uint32_t first, uint32_t first_inst) {
    return handle_draw(cmd, v, inst, first, 0, first_inst, false);
}

static bool on_draw_indexed(command_list* cmd, uint32_t idx, uint32_t inst, uint32_t first, int32_t base, uint32_t first_inst) {
    return handle_draw(cmd, idx, inst, first, base, first_inst, true);
}

static void tick() {
    if (!installed) return;
    const bool want = g_settings.s2_enhancements && g_settings.s2_reticle;
    const bool prev = g_protect.exchange(want, std::memory_order_release);
    if (prev && !want) {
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
}

static void events(bool add) {
    if (add) installed = is_stalker2();
    if (!installed) return;
    if (!add) {
        g_protect.store(false, std::memory_order_release);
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
