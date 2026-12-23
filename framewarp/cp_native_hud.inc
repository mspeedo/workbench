// Phase 2: Native Cyberpunk 2077 RGBA8 HUD surface capture via ReShade barrier event.
// Captures mip 0 of REDengine's premultiplied HUD render target (hud_rt_signature from
// dariulone/cyberpunk-vr-port) into a 2-slot ping-pong texture when it transitions
// RENDER_TARGET -> SHADER_RESOURCE, giving kCPScene exact native HUD alpha with zero
// risk to HDR10 PQ tonemapping, exposure, or pause/inventory menus.
namespace cp_native_hud {

struct State {
    std::mutex lock;
    ComPtr<ID3D12Resource> tex[2];
    UINT w = 0, h = 0;
    std::atomic<int> ready{-1};
    std::atomic<uint64_t> stamp_ms{0};
    uint32_t last_token = 0xFFFFFFFFu;
    uint64_t last_copy_ms = 0;
    std::atomic<UINT> target_w{0}, target_h{0};
    bool logged = false;
    bool registered = false;

    // One-shot HUD composite probe (zero overhead when probe_until_ms == 0).
    std::atomic<uint64_t> probe_until_ms{0};
    std::atomic<uint64_t> hud_barrier_ms{0};
    std::atomic<void*> hud_barrier_list{nullptr};
    std::mutex pipe_lock;
    struct CsInfo { uint64_t hash; size_t size; };
    std::unordered_map<uint64_t, CsInfo> cs_pipes;
    std::mutex probe_lock;
    struct ProbeKey { uint8_t kind; uint8_t same_list; uint64_t cs; uint32_t gx, gy, gz; };
    ProbeKey probe_seen[128]{};
    unsigned probe_seen_count = 0;
};
inline State g_state;

inline uint64_t fnv1a64(const void* ptr, size_t n) {
    if (!ptr || !n) return 0;
    const auto* p = static_cast<const unsigned char*>(ptr);
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

inline void request_probe() {
    std::lock_guard<std::mutex> lk(g_state.probe_lock);
    g_state.probe_seen_count = 0;
    g_state.hud_barrier_ms.store(0, std::memory_order_relaxed);
    g_state.hud_barrier_list.store(nullptr, std::memory_order_relaxed);
    g_state.probe_until_ms.store(GetTickCount64() + 150, std::memory_order_release);
    logf(Log::info, "CP2077 HUD composite probe armed (150 ms)...");
}

inline void note_probe(uint8_t kind, uint8_t same_list, uint64_t cs, size_t sz,
                       uint32_t gx, uint32_t gy, uint32_t gz, uint32_t extra, int64_t dt_ms) {
    std::lock_guard<std::mutex> lk(g_state.probe_lock);
    for (unsigned i = 0; i < g_state.probe_seen_count; ++i) {
        const auto& k = g_state.probe_seen[i];
        if (k.kind == kind && k.same_list == same_list && k.cs == cs &&
            k.gx == gx && k.gy == gy && k.gz == gz)
            return;
    }
    if (g_state.probe_seen_count >= 128) return;
    g_state.probe_seen[g_state.probe_seen_count++] = {kind, same_list, cs, gx, gy, gz};
    const char* label = kind == 1 ? "Dispatch" : kind == 2 ? "Indirect" : "BlurBarrier";
    logf(Log::info, "CP2077 HUD probe [%s]: cs=0x%016llX sz=%zu g=(%u,%u,%u) extra=%u same_list=%u dt=%lldms",
         label, (unsigned long long)cs, sz, gx, gy, gz, extra, unsigned(same_list), (long long)dt_ms);
}

inline void set_target_dims(UINT w, UINT h) {
    g_state.target_w.store(w, std::memory_order_relaxed);
    g_state.target_h.store(h, std::memory_order_relaxed);
}

inline void reset() {
    std::lock_guard<std::mutex> lk(g_state.lock);
    g_state.ready.store(-1, std::memory_order_release);
    g_state.stamp_ms.store(0, std::memory_order_relaxed);
    g_state.tex[0].Reset();
    g_state.tex[1].Reset();
    g_state.w = g_state.h = 0;
    g_state.last_token = 0xFFFFFFFFu;
    g_state.last_copy_ms = 0;
    g_state.logged = false;
}

inline ID3D12Resource* current(UINT expect_w, UINT expect_h) {
    const int idx = g_state.ready.load(std::memory_order_acquire);
    if (idx < 0 || idx > 1) return nullptr;
    if (GetTickCount64() - g_state.stamp_ms.load(std::memory_order_relaxed) > 250) return nullptr;
    std::lock_guard<std::mutex> lk(g_state.lock);
    if (!g_state.tex[idx] || !g_state.w || !g_state.h) return nullptr;
    if (expect_w && expect_h) {
        const float ratio = (float(g_state.w) * float(expect_h)) / (float(g_state.h) * float(expect_w));
        if (std::fabs(ratio - 1.0f) > 0.04f) return nullptr;
    }
    return g_state.tex[idx].Get();
}

inline bool matches_hud_rt(const D3D12_RESOURCE_DESC& d, UINT tw, UINT th) {
    if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) return false;
    if (d.MipLevels <= 1 || d.DepthOrArraySize != 1 || d.SampleDesc.Count != 1) return false;
    if (!(d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) return false;
    if (d.Width < 640 || d.Height < 360 || d.Width > 16384 || d.Height > 8640) return false;
    if (d.Format != DXGI_FORMAT_R8G8B8A8_UNORM &&
        d.Format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB &&
        d.Format != DXGI_FORMAT_R8G8B8A8_TYPELESS)
        return false;
    if (tw && th) {
        const float ratio = (float(d.Width) * float(th)) / (float(d.Height) * float(tw));
        if (std::fabs(ratio - 1.0f) > 0.03f) return false;
    }
    return true;
}

inline bool matches_hud_blur(const D3D12_RESOURCE_DESC& d, UINT tw) {
    if (!tw || d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) return false;
    if (d.MipLevels != 4 || d.DepthOrArraySize != 1 || d.SampleDesc.Count != 1) return false;
    if (!(d.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS)) return false;
    if (d.Format != DXGI_FORMAT_R8G8B8A8_UNORM &&
        d.Format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB &&
        d.Format != DXGI_FORMAT_R8G8B8A8_TYPELESS)
        return false;
    const UINT half = tw / 2;
    return d.Width + 1 >= half && d.Width <= half + 1;
}

inline void on_init_pipeline(reshade::api::device* dev, reshade::api::pipeline_layout,
                             uint32_t count, const reshade::api::pipeline_subobject* sub,
                             reshade::api::pipeline pipe) {
    if (!pipe.handle || !dev || dev->get_api() != reshade::api::device_api::d3d12) return;
    if (!cp_engine::is_cyberpunk()) return;
    for (uint32_t i = 0; i < count; ++i) {
        if (sub[i].type != reshade::api::pipeline_subobject_type::compute_shader) continue;
        if (!sub[i].data || !sub[i].count) continue;
        const auto* sh = static_cast<const reshade::api::shader_desc*>(sub[i].data);
        const uint64_t h = fnv1a64(sh->code, sh->code_size);
        if (h) {
            std::lock_guard<std::mutex> lk(g_state.pipe_lock);
            g_state.cs_pipes[pipe.handle] = {h, sh->code_size};
        }
        return;
    }
}

inline void on_destroy_pipeline(reshade::api::device*, reshade::api::pipeline pipe) {
    if (!pipe.handle) return;
    std::lock_guard<std::mutex> lk(g_state.pipe_lock);
    g_state.cs_pipes.erase(pipe.handle);
}

inline thread_local uint64_t t_bound_cs = 0;
inline thread_local size_t t_bound_cs_sz = 0;
inline thread_local void* t_bound_list = nullptr;

inline void on_bind_pipeline(reshade::api::command_list* cmd_list,
                             reshade::api::pipeline_stage stages,
                             reshade::api::pipeline pipe) {
    if (g_state.probe_until_ms.load(std::memory_order_relaxed) == 0) return;
    if ((static_cast<uint32_t>(stages) & static_cast<uint32_t>(reshade::api::pipeline_stage::compute_shader)) == 0)
        return;
    if (GetTickCount64() >= g_state.probe_until_ms.load(std::memory_order_relaxed)) return;
    uint64_t h = 0;
    size_t sz = 0;
    if (pipe.handle) {
        std::lock_guard<std::mutex> lk(g_state.pipe_lock);
        auto it = g_state.cs_pipes.find(pipe.handle);
        if (it != g_state.cs_pipes.end()) { h = it->second.hash; sz = it->second.size; }
    }
    t_bound_cs = h;
    t_bound_cs_sz = sz;
    t_bound_list = cmd_list ? reinterpret_cast<void*>(cmd_list->get_native()) : nullptr;
}

inline bool on_dispatch(reshade::api::command_list* cmd_list, uint32_t gx, uint32_t gy, uint32_t gz) {
    const uint64_t until = g_state.probe_until_ms.load(std::memory_order_relaxed);
    if (!until) return false;
    const uint64_t now = GetTickCount64();
    if (now >= until) { g_state.probe_until_ms.store(0, std::memory_order_relaxed); return false; }
    const uint64_t hms = g_state.hud_barrier_ms.load(std::memory_order_relaxed);
    if (!hms || now < hms || now - hms > 20) return false;
    void* cur = cmd_list ? reinterpret_cast<void*>(cmd_list->get_native()) : nullptr;
    const uint64_t cs = (cur == t_bound_list) ? t_bound_cs : 0;
    const size_t sz = (cur == t_bound_list) ? t_bound_cs_sz : 0;
    const uint8_t same = (cur && cur == g_state.hud_barrier_list.load(std::memory_order_relaxed)) ? 1 : 0;
    note_probe(1, same, cs, sz, gx, gy, gz, 0, int64_t(now - hms));
    return false;
}

inline bool on_dispatch_indirect(reshade::api::command_list* cmd_list, reshade::api::indirect_command type,
                                 reshade::api::resource, uint64_t, uint32_t draw_count, uint32_t stride) {
    const uint64_t until = g_state.probe_until_ms.load(std::memory_order_relaxed);
    if (!until) return false;
    const uint64_t now = GetTickCount64();
    if (now >= until) { g_state.probe_until_ms.store(0, std::memory_order_relaxed); return false; }
    if (type != reshade::api::indirect_command::dispatch && type != reshade::api::indirect_command::unknown)
        return false;
    const uint64_t hms = g_state.hud_barrier_ms.load(std::memory_order_relaxed);
    if (!hms || now < hms || now - hms > 20) return false;
    void* cur = cmd_list ? reinterpret_cast<void*>(cmd_list->get_native()) : nullptr;
    const uint64_t cs = (cur == t_bound_list) ? t_bound_cs : 0;
    const size_t sz = (cur == t_bound_list) ? t_bound_cs_sz : 0;
    const uint8_t same = (cur && cur == g_state.hud_barrier_list.load(std::memory_order_relaxed)) ? 1 : 0;
    note_probe(2, same, cs, sz, draw_count, stride, uint32_t(type), 0, int64_t(now - hms));
    return false;
}

inline void on_barrier(reshade::api::command_list* cmd_list, uint32_t count,
                       const reshade::api::resource* resources,
                       const reshade::api::resource_usage* old_states,
                       const reshade::api::resource_usage* new_states) {
    if (!cmd_list || !count || !resources || !old_states || !new_states) return;
    if (!g_settings.cp_hud || !g_settings.enabled || !cp_engine::is_cyberpunk()) return;
    if (!g_dev.dev) return;

    const UINT tw = g_state.target_w.load(std::memory_order_relaxed);
    const UINT th = g_state.target_h.load(std::memory_order_relaxed);
    if (!tw || !th) return;

    const bool probing = g_state.probe_until_ms.load(std::memory_order_relaxed) != 0 &&
                         GetTickCount64() < g_state.probe_until_ms.load(std::memory_order_relaxed);

    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t ns = static_cast<uint32_t>(new_states[i]);
        const uint32_t srMask = static_cast<uint32_t>(reshade::api::resource_usage::shader_resource);
        if ((ns & srMask) == 0) continue;
        auto* src = reinterpret_cast<ID3D12Resource*>(resources[i].handle);
        if (!src) continue;

        if (probing && old_states[i] == reshade::api::resource_usage::unordered_access) {
            const D3D12_RESOURCE_DESC d = src->GetDesc();
            if (matches_hud_blur(d, tw)) {
                const uint64_t now = GetTickCount64();
                const uint64_t hms = g_state.hud_barrier_ms.load(std::memory_order_relaxed);
                void* cur = reinterpret_cast<void*>(cmd_list->get_native());
                const uint8_t same = (cur && cur == g_state.hud_barrier_list.load(std::memory_order_relaxed)) ? 1 : 0;
                note_probe(3, same, 0, 0, UINT(d.Width), d.Height, d.MipLevels, UINT(d.Format), hms ? int64_t(now - hms) : -1);
            }
            continue;
        }
        if (old_states[i] != reshade::api::resource_usage::render_target) continue;

        const D3D12_RESOURCE_DESC d = src->GetDesc();
        if (!matches_hud_rt(d, tw, th)) continue;

        auto* L = reinterpret_cast<ID3D12GraphicsCommandList*>(cmd_list->get_native());
        if (!L || L->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;

        if (probing) {
            g_state.hud_barrier_list.store(L, std::memory_order_relaxed);
            g_state.hud_barrier_ms.store(GetTickCount64(), std::memory_order_release);
        }

        uint32_t tok = 0;
        const bool has_tok = camera::cp_frame(tok);
        const uint64_t now = GetTickCount64();

        std::lock_guard<std::mutex> lk(g_state.lock);
        if (has_tok && tok == g_state.last_token && now - g_state.last_copy_ms < 50) return;
        if (!has_tok && now - g_state.last_copy_ms < 2) return;

        const UINT w = UINT(d.Width), h = d.Height;
        if (g_state.w != w || g_state.h != h) {
            g_state.ready.store(-1, std::memory_order_release);
            g_state.tex[0].Reset();
            g_state.tex[1].Reset();
            g_state.w = w;
            g_state.h = h;
        }
        const int cur = g_state.ready.load(std::memory_order_relaxed);
        const int next = (cur == 0) ? 1 : 0;
        if (!g_state.tex[next]) {
            g_state.tex[next] = make_texture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM,
                                             D3D12_RESOURCE_FLAG_NONE, kAllSrv,
                                             L"CP2077 native RGBA8 HUD snapshot");
            if (!g_state.tex[next]) return;
        }

        D3D12_RESOURCE_STATES curState = D3D12_RESOURCE_STATE_COMMON;
        if (ns & static_cast<uint32_t>(reshade::api::resource_usage::shader_resource_pixel))
            curState |= D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        if (ns & static_cast<uint32_t>(reshade::api::resource_usage::shader_resource_non_pixel))
            curState |= D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        if (curState == D3D12_RESOURCE_STATE_COMMON)
            curState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

        ID3D12Resource* dst = g_state.tex[next].Get();
        D3D12_RESOURCE_BARRIER pre[2]{};
        pre[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        pre[0].Transition = {src, 0, curState, D3D12_RESOURCE_STATE_COPY_SOURCE};
        pre[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        pre[1].Transition = {dst, 0, kAllSrv, D3D12_RESOURCE_STATE_COPY_DEST};
        L->ResourceBarrier(2, pre);

        D3D12_TEXTURE_COPY_LOCATION to{}, from{};
        to.pResource = dst;
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = 0;
        from.pResource = src;
        from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        from.SubresourceIndex = 0;
        L->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);

        D3D12_RESOURCE_BARRIER post[2]{};
        post[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        post[0].Transition = {dst, 0, D3D12_RESOURCE_STATE_COPY_DEST, kAllSrv};
        post[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        post[1].Transition = {src, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, curState};
        L->ResourceBarrier(2, post);

        g_state.last_token = tok;
        g_state.last_copy_ms = now;
        g_state.stamp_ms.store(now, std::memory_order_relaxed);
        g_state.ready.store(next, std::memory_order_release);
        if (!g_state.logged) {
            g_state.logged = true;
            logf(Log::info, "CP2077 native HUD surface captured: %ux%u mips=%u fmt=%u",
                 w, h, unsigned(d.MipLevels), unsigned(d.Format));
        }
        return;
    }
}

inline void events(bool add) {
    if (add) {
        if (g_state.registered) return;
        reshade::register_event<reshade::addon_event::init_pipeline>(on_init_pipeline);
        reshade::register_event<reshade::addon_event::destroy_pipeline>(on_destroy_pipeline);
        reshade::register_event<reshade::addon_event::bind_pipeline>(on_bind_pipeline);
        reshade::register_event<reshade::addon_event::dispatch>(on_dispatch);
        reshade::register_event<reshade::addon_event::draw_or_dispatch_indirect>(on_dispatch_indirect);
        reshade::register_event<reshade::addon_event::barrier>(on_barrier);
        g_state.registered = true;
    } else {
        if (!g_state.registered) return;
        reshade::unregister_event<reshade::addon_event::barrier>(on_barrier);
        reshade::unregister_event<reshade::addon_event::draw_or_dispatch_indirect>(on_dispatch_indirect);
        reshade::unregister_event<reshade::addon_event::dispatch>(on_dispatch);
        reshade::unregister_event<reshade::addon_event::bind_pipeline>(on_bind_pipeline);
        reshade::unregister_event<reshade::addon_event::destroy_pipeline>(on_destroy_pipeline);
        reshade::unregister_event<reshade::addon_event::init_pipeline>(on_init_pipeline);
        g_state.registered = false;
        reset();
    }
}

}  // namespace cp_native_hud
