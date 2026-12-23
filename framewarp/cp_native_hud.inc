// Phase 2/3: Native Cyberpunk 2077 RGBA8 HUD capture + optional pre-FG suppression.
// Captures mip 0 of REDengine's premultiplied HUD render target (hud_rt_signature from
// dariulone/cyberpunk-vr-port) into a 2-slot ping-pong texture when it transitions
// RENDER_TARGET -> SHADER_RESOURCE (before mip-chain / blur / PipelineState_576).
// When Pre-FG native HUD suppression is enabled, clears mip 0 to (0,0,0,0) right after
// copying so PipelineState_576 and DLSS-G produce a 100% HUD-free 3D scene while
// kCPScene + ps_main composite the curved native HUD cleanly after FrameWarp.
namespace cp_native_hud {

struct State {
    std::mutex lock;
    ComPtr<ID3D12Resource> tex[2];
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    UINT w = 0, h = 0;
    std::atomic<int> ready{-1};
    std::atomic<uint64_t> stamp_ms{0};
    std::atomic<uint64_t> last_active_ms{0};
    std::atomic<uint64_t> suppressed_ms{0};
    std::atomic<bool> last_barrier_suppressed{false};
    uint32_t last_token = 0xFFFFFFFFu;
    uint64_t last_copy_ms = 0;
    std::atomic<UINT> target_w{0}, target_h{0};
    bool logged = false;
    bool logged_suppress = false;
    bool registered = false;
};
inline State g_state;

inline void note_convert(UINT w, UINT h) {
    g_state.target_w.store(w, std::memory_order_relaxed);
    g_state.target_h.store(h, std::memory_order_relaxed);
}

inline void note_active() {
    g_state.last_active_ms.store(GetTickCount64(), std::memory_order_relaxed);
}

inline void pause() {
    g_state.last_active_ms.store(0, std::memory_order_relaxed);
}

inline bool is_suppressed() {
    if (!g_settings.cp_hud_fix) return false;
    if (!g_state.last_barrier_suppressed.load(std::memory_order_acquire)) return false;
    const uint64_t sms = g_state.suppressed_ms.load(std::memory_order_relaxed);
    const uint64_t timeout = g_state.last_active_ms.load(std::memory_order_relaxed) ? 1000u : 60u;
    return sms != 0 && (GetTickCount64() - sms < timeout);
}

inline void reset() {
    std::lock_guard<std::mutex> lk(g_state.lock);
    g_state.ready.store(-1, std::memory_order_release);
    g_state.stamp_ms.store(0, std::memory_order_relaxed);
    g_state.suppressed_ms.store(0, std::memory_order_relaxed);
    g_state.last_barrier_suppressed.store(false, std::memory_order_release);
    g_state.tex[0].Reset();
    g_state.tex[1].Reset();
    g_state.rtv_heap.Reset();
    g_state.w = g_state.h = 0;
    g_state.last_token = 0xFFFFFFFFu;
    g_state.last_copy_ms = 0;
    g_state.logged = false;
    g_state.logged_suppress = false;
}

inline ID3D12Resource* current(UINT expect_w, UINT expect_h) {
    const int idx = g_state.ready.load(std::memory_order_acquire);
    if (idx < 0 || idx > 1) return nullptr;
    if (GetTickCount64() - g_state.stamp_ms.load(std::memory_order_relaxed) > 1000) return nullptr;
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

inline void on_barrier(reshade::api::command_list* cmd_list, uint32_t count,
                       const reshade::api::resource* resources,
                       const reshade::api::resource_usage* old_states,
                       const reshade::api::resource_usage* new_states) {
    if (!cmd_list || !count || !resources || !old_states || !new_states) return;
    if (!g_settings.cp_hud || !g_settings.cp_hud_fix || g_settings.present_mode || !cp_engine::is_cyberpunk()) return;
    auto* dev = cmd_list->get_device();
    if (!dev || dev->get_api() != reshade::api::device_api::d3d12) return;
    if (!g_dev.dev) return;

    const UINT tw = g_state.target_w.load(std::memory_order_relaxed);
    const UINT th = g_state.target_h.load(std::memory_order_relaxed);

    for (uint32_t i = 0; i < count; ++i) {
        if (!resources[i].handle) continue;
        const uint32_t os = static_cast<uint32_t>(old_states[i]);
        const uint32_t ns = static_cast<uint32_t>(new_states[i]);
        if ((os & static_cast<uint32_t>(reshade::api::resource_usage::render_target)) == 0) continue;
        if ((ns & static_cast<uint32_t>(reshade::api::resource_usage::shader_resource)) == 0) continue;

        auto* src = reinterpret_cast<ID3D12Resource*>(resources[i].handle);
        const D3D12_RESOURCE_DESC d = src->GetDesc();
        if (!matches_hud_rt(d, tw, th)) continue;

        auto* L = reinterpret_cast<ID3D12GraphicsCommandList*>(cmd_list->get_native());
        if (!L || L->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;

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
            g_state.tex[next] = make_texture(w, h, DXGI_FORMAT_R8G8B8A8_TYPELESS,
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

        const uint64_t lam = g_state.last_active_ms.load(std::memory_order_relaxed);
        bool suppressed = false;
        if (g_settings.enabled && g_settings.cp_hud_fix && lam && (now - lam < 250)) {
            if (!g_state.rtv_heap) {
                D3D12_DESCRIPTOR_HEAP_DESC hd{};
                hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
                hd.NumDescriptors = 1;
                hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
                g_dev.dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_state.rtv_heap));
            }
            if (g_state.rtv_heap) {
                D3D12_RESOURCE_BARRIER mid[2]{};
                mid[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                mid[0].Transition = {dst, 0, D3D12_RESOURCE_STATE_COPY_DEST, kAllSrv};
                mid[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                mid[1].Transition = {src, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET};
                L->ResourceBarrier(2, mid);

                D3D12_RENDER_TARGET_VIEW_DESC rtvd{};
                rtvd.Format = (d.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS)
                                  ? DXGI_FORMAT_R8G8B8A8_UNORM
                                  : d.Format;
                rtvd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                rtvd.Texture2D.MipSlice = 0;
                rtvd.Texture2D.PlaneSlice = 0;
                const D3D12_CPU_DESCRIPTOR_HANDLE rtv = g_state.rtv_heap->GetCPUDescriptorHandleForHeapStart();
                g_dev.dev->CreateRenderTargetView(src, &rtvd, rtv);
                const float zero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                L->ClearRenderTargetView(rtv, zero, 0, nullptr);

                D3D12_RESOURCE_BARRIER done{};
                done.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                done.Transition = {src, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, curState};
                L->ResourceBarrier(1, &done);
                suppressed = true;
            }
        }
        if (!suppressed) {
            D3D12_RESOURCE_BARRIER post[2]{};
            post[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            post[0].Transition = {dst, 0, D3D12_RESOURCE_STATE_COPY_DEST, kAllSrv};
            post[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            post[1].Transition = {src, 0, D3D12_RESOURCE_STATE_COPY_SOURCE, curState};
            L->ResourceBarrier(2, post);
        }

        g_state.last_token = tok;
        g_state.last_copy_ms = now;
        g_state.stamp_ms.store(now, std::memory_order_relaxed);
        g_state.last_barrier_suppressed.store(suppressed, std::memory_order_release);
        if (suppressed) {
            g_state.suppressed_ms.store(now, std::memory_order_relaxed);
            if (!g_state.logged_suppress) {
                g_state.logged_suppress = true;
                logf(Log::info, "CP2077 pre-FG native HUD suppression active (%ux%u fmt=%u)",
                     w, h, unsigned(d.Format));
            }
        }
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
        reshade::register_event<reshade::addon_event::barrier>(on_barrier);
        g_state.registered = true;
    } else {
        if (!g_state.registered) return;
        reshade::unregister_event<reshade::addon_event::barrier>(on_barrier);
        g_state.registered = false;
        reset();
    }
}

}  // namespace cp_native_hud
