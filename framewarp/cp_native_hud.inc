// Pre-FG RGBA8 HUD capture. The game records the copy on its direct list.
// As for Streamline snapshots, the present queue orders copies before reads.
namespace cp_native_hud {

struct Capture : cp_tracking::HudStamp {
    ComPtr<ID3D12Resource> tex;
    reshade::api::command_list* recording = nullptr;
    uint64_t epoch = 0;
};

struct State {
    std::mutex lock;
    Capture pool[kSlots+3]; // outstanding reads, last displayed, latest, spare
    ComPtr<ID3D12DescriptorHeap> rtv_heap;
    UINT w = 0, h = 0;
    uint64_t serial = 0, epoch = 0;
    std::atomic<unsigned> pending{0};
    int latest = -1, displayed = -1;
    std::atomic<uint64_t> last_active_ms{0};
    std::atomic<bool> replayable{false};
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
    g_state.replayable.store(false, std::memory_order_release);
    g_state.last_barrier_suppressed.store(false, std::memory_order_release);
    g_state.last_active_ms.store(0, std::memory_order_relaxed);
}

inline bool is_suppressed() {
    return g_settings.cp_hud && g_settings.cp_hud_fix && !g_settings.present_mode &&
           g_state.last_barrier_suppressed.load(std::memory_order_acquire);
}

// Device teardown calls this after draining the queue. A resize never
// releases a pending reader or a game list's copy destination here.
inline void reset() {
    std::lock_guard<std::mutex> lk(g_state.lock);
    pause();
    note_convert(0,0);
    g_state.last_barrier_suppressed.store(false, std::memory_order_release);
    for (auto& e : g_state.pool) e = Capture{};
    g_state.pending.store(0, std::memory_order_release);
    g_state.latest = g_state.displayed = -1;
    g_state.rtv_heap.Reset();
    g_state.w = g_state.h = 0;
    g_state.last_token = 0xFFFFFFFFu;
    g_state.last_copy_ms = 0;
    g_state.logged = g_state.logged_suppress = false;
}

inline ComPtr<ID3D12Resource> acquire(UINT w, UINT h, uint32_t token, Prep& p) {
    std::lock_guard<std::mutex> lk(g_state.lock);
    if (!is_suppressed() || !g_state.h || !w || !h) return {};
    const float ratio = (float(g_state.w)*float(h))/(float(g_state.h)*float(w));
    if (std::fabs(ratio-1.f) > .04f) return {};
    const int idx = cp_tracking::chooseHud(g_state.pool, g_state.latest, g_state.displayed, token);
    if (idx < 0) return {};
    auto& e = g_state.pool[idx];
    e.fence = g_dev.fence_next + 1;
    p.hudSerial=e.serial;
    p.hudEpoch=e.epoch;
    p.hudExact=e.indexed && e.token==token;
    g_state.displayed = idx;
    return e.tex;
}

// A game list may be recorded several presents in advance. Publish only
// on submission. A reset without submission cancels the recording.
inline void finish(reshade::api::command_list* cmd, bool submit) {
    if (!g_state.pending.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lk(g_state.lock);
    for (int i = 0; i < kSlots+3; ++i) {
        auto& e = g_state.pool[i];
        if (!cmd || e.recording != cmd) continue;
        e.recording = nullptr;
        g_state.pending.fetch_sub(1, std::memory_order_release);
        if (!submit) {
            g_state.last_copy_ms = 0;
            continue;
        }
        e.serial = ++g_state.serial;
        if (!g_state.last_active_ms.load() || e.epoch != g_state.epoch) { e.indexed = false; continue; }
        g_state.latest = i;
        g_state.last_barrier_suppressed.store(true, std::memory_order_release);
    }
}
inline void submitted(reshade::api::command_queue*, reshade::api::command_list* cmd) {
    finish(cmd, true);
}
inline void discarded(reshade::api::command_list* cmd) { finish(cmd, false); }

// Cover unconsumed captures too, including a capture skipped on a hitch.
inline void seal_copies() {
    std::lock_guard<std::mutex> lk(g_state.lock);
    for (auto& e : g_state.pool)
        if (e.serial && !e.fence) e.fence = g_dev.fence_next + 1;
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
    if (!g_dev.ready.load(std::memory_order_acquire)) return;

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

        std::shared_lock<std::shared_mutex> device(g_dev_lock, std::try_to_lock);
        if (!device.owns_lock() || !g_dev.ready.load() || !g_dev.fence ||
            reinterpret_cast<ID3D12Device*>(dev->get_native()) != g_dev.native) return;
        auto* L = reinterpret_cast<ID3D12GraphicsCommandList*>(cmd_list->get_native());
        if (!L || L->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT) return;

        uint32_t tok = 0;
        const bool has_tok = camera::cp_frame(tok);
        const uint64_t now = GetTickCount64();

        std::lock_guard<std::mutex> lk(g_state.lock);
        if (has_tok && tok == g_state.last_token && now - g_state.last_copy_ms < 50) return;
        if (!has_tok && now - g_state.last_copy_ms < 2) return;

        const auto passThrough = [] {
            g_state.replayable.store(false,std::memory_order_release);
            g_state.last_barrier_suppressed.store(false, std::memory_order_release);
            g_state.displayed = g_state.latest = -1;
            ++g_state.epoch;
            for (auto& e : g_state.pool) e.indexed = false;
        };
        const uint64_t lam = g_state.last_active_ms.load(std::memory_order_relaxed);
        if (!g_settings.enabled || !lam || (now-lam >= 250 && !g_state.replayable.load(std::memory_order_acquire))) {
            passThrough();
            return;
        }
        const UINT w = UINT(d.Width), h = d.Height;
        if (g_state.w != w || g_state.h != h) {
            passThrough();
            g_state.w = w;
            g_state.h = h;
        }
        const uint64_t completed = g_dev.fence->GetCompletedValue();
        int next = -1;
        for (int j = 0; j < kSlots+3; ++j) {
            const auto& e = g_state.pool[j];
            if (e.recording || j == g_state.latest || j == g_state.displayed || !e.writable(completed)) continue;
            if (next < 0 || e.serial < g_state.pool[next].serial) next = j;
            // Recycle completed allocations before growing the pool.
            if (e.tex && e.tex->GetDesc().Width == w && e.tex->GetDesc().Height == h) {
                next = j;
                break;
            }
        }
        D3D12_RESOURCE_STATES curState = D3D12_RESOURCE_STATE_COMMON;
        if (ns & static_cast<uint32_t>(reshade::api::resource_usage::shader_resource_pixel))
            curState |= D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        if (ns & static_cast<uint32_t>(reshade::api::resource_usage::shader_resource_non_pixel))
            curState |= D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        if (curState == D3D12_RESOURCE_STATE_COMMON)
            curState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

        auto clearHud = [&] {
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
        };
        // No writable capture: keep the complete previously composited layer
        // and clear only the game's HUD. Never overwrite an in-flight texture.
        auto replayOrPass = [&] {
            if (!g_state.replayable.load(std::memory_order_acquire) ||
                !g_state.last_barrier_suppressed.load() || !g_state.rtv_heap ||
                g_state.displayed < 0) { passThrough(); return; }
            D3D12_RESOURCE_BARRIER change{};
            change.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            change.Transition = {src,0,curState,D3D12_RESOURCE_STATE_RENDER_TARGET};
            L->ResourceBarrier(1,&change);
            clearHud();
            change.Transition = {src,0,D3D12_RESOURCE_STATE_RENDER_TARGET,curState};
            L->ResourceBarrier(1,&change);
            g_state.last_token=tok;
            g_state.last_copy_ms=now;
        };
        if (next < 0) { replayOrPass(); return; }
        auto& capture = g_state.pool[next];
        if (!capture.tex || capture.tex->GetDesc().Width != w || capture.tex->GetDesc().Height != h) {
            auto tex = make_texture(w, h, DXGI_FORMAT_R8G8B8A8_TYPELESS,
                                    D3D12_RESOURCE_FLAG_NONE, kAllSrv, L"CP2077 native HUD snapshot");
            if (!tex) { replayOrPass(); return; }
            bury(std::move(capture.tex));
            capture.tex = std::move(tex);
        }

        ID3D12Resource* dst = capture.tex.Get();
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

        bool suppressed = false;
        {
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

                clearHud();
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
        capture.serial = capture.fence = 0;
        capture.indexed = has_tok;
        capture.token = tok;
        capture.recording = cmd_list;
        capture.epoch = g_state.epoch;
        g_state.pending.fetch_add(1, std::memory_order_release);
        if (!suppressed) { passThrough(); return; }
        if (!g_state.logged_suppress) {
            g_state.logged_suppress = true;
            logf(Log::info, "CP2077 pre-FG native HUD suppression active (%ux%u fmt=%u)",
                 w, h, unsigned(d.Format));
        }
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
        reshade::register_event<reshade::addon_event::execute_command_list>(submitted);
        reshade::register_event<reshade::addon_event::reset_command_list>(discarded);
        reshade::register_event<reshade::addon_event::destroy_command_list>(discarded);
        g_state.registered = true;
    } else {
        if (!g_state.registered) return;
        reshade::unregister_event<reshade::addon_event::barrier>(on_barrier);
        reshade::unregister_event<reshade::addon_event::execute_command_list>(submitted);
        reshade::unregister_event<reshade::addon_event::reset_command_list>(discarded);
        reshade::unregister_event<reshade::addon_event::destroy_command_list>(discarded);
        g_state.registered = false;
        pause();
    }
}

}  // namespace cp_native_hud
