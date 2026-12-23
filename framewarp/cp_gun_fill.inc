// Experimental OSR-style temporal disocclusion fill for Cyberpunk 2077's first-person gun/arms.
// Keeps a 3-slot ring buffer of the previous 2 real frames' HUD-less color, gun mask, and camera
// pose (updated once per base game frame). On gun disocclusion pixels (where destination mask == 0
// but the rotated source lands inside mask == 1), kBlit/kSightBlit reprojects into the previous
// 1-2 real frames to fill the hole with real background pixels instead of Latewarp's stretched smear.
namespace cp_gun_fill {

struct Entry {
    ComPtr<ID3D12Resource> color;
    ComPtr<ID3D12Resource> mask;
    DXGI_FORMAT color_fmt = DXGI_FORMAT_UNKNOWN;
    uint32_t w = 0, h = 0;
    CamParams cam{};
    int64_t qpc = 0;
    bool valid = false;
};

struct State {
    Entry entries[3]{};
    int head = -1;            // newest completed real-frame slot (0..2), or -1
    uint32_t last_sl = 0xFFFFFFFFu;
};

static State g_state{};

inline void reset() {
    g_state = State{};
}

inline bool pose_turn(const camera::Pose& cur, const camera::Pose& hist, float& dyaw, float& dpitch) {
    if (!cur.ok || !hist.ok || cur.axis != hist.axis || cur.up_side != hist.up_side) return false;
    const float dot_f = cur.fwd[0] * hist.fwd[0] + cur.fwd[1] * hist.fwd[1] + cur.fwd[2] * hist.fwd[2];
    if (dot_f < 0.85f) return false;
    if (cur.pos_ok && hist.pos_ok) {
        const float dx = cur.pos[0] - hist.pos[0];
        const float dy = cur.pos[1] - hist.pos[1];
        const float dz = cur.pos[2] - hist.pos[2];
        if (dx * dx + dy * dy + dz * dz > 4.0f) return false;  // reject teleports / cuts (> 2 m)
    }
    float h[3] = {hist.fwd[0], hist.fwd[1], hist.fwd[2]};
    float hb[3] = {cur.fwd[0], cur.fwd[1], cur.fwd[2]};
    float rb[3] = {cur.right[0], cur.right[1], cur.right[2]};
    h[cur.axis] = hb[cur.axis] = rb[cur.axis] = 0.0f;
    const float nb = std::sqrt(hb[0] * hb[0] + hb[1] * hb[1] + hb[2] * hb[2]);
    if (nb < 1e-3f) return false;
    for (float& d : hb) d /= nb;
    const float along = rb[0] * hb[0] + rb[1] * hb[1] + rb[2] * hb[2];
    for (int i = 0; i < 3; ++i) rb[i] -= along * hb[i];
    const float nr = std::sqrt(rb[0] * rb[0] + rb[1] * rb[1] + rb[2] * rb[2]);
    if (nr < 1e-3f) return false;
    for (float& d : rb) d /= nr;
    const float dot_r = h[0] * rb[0] + h[1] * rb[1] + h[2] * rb[2];
    const float dot_h = h[0] * hb[0] + h[1] * hb[1] + h[2] * hb[2];
    dyaw = std::atan2(dot_r, dot_h);
    dpitch = hist.pitch - cur.pitch;
    return std::isfinite(dyaw) && std::isfinite(dpitch);
}

inline bool build_hist_matrix(float out[16], const CamParams& cur, const View& sv, const Entry& h) {
    using namespace DirectX;
    if (!h.valid || !cur.base.ok || !h.cam.base.ok) return false;
    if (!(cur.vfov > 0.05f && cur.vfov < 3.0f && h.cam.vfov > 0.05f && h.cam.vfov < 3.0f)) return false;
    if (std::fabs(cur.vfov - h.cam.vfov) > 0.35f) return false;
    float dyaw = 0.0f, dpitch = 0.0f;
    if (!pose_turn(cur.base, h.cam.base, dyaw, dpitch)) return false;
    const float near_o = std::max(cur.near_o, 1e-5f);
    const float far_o = std::max(cur.far_o, near_o * 2.0f);
    const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    const XMMATRIX proj_cur = XMMatrixPerspectiveFovLH(cur.vfov, cur.aspect, near_o, far_o);
    const XMMATRIX proj_hist = XMMatrixPerspectiveFovLH(h.cam.vfov, h.cam.aspect, near_o, far_o);
    const XMMATRIX target_v = XMMatrixLookToLH(XMVectorZero(), view_forward(cur, sv.yaw + cur.extra_yaw, sv.pitch), up);
    const XMMATRIX hist_v = XMMatrixLookToLH(XMVectorZero(), view_forward(cur, dyaw, dpitch), up);
    const XMMATRIX m = XMMatrixInverse(nullptr, target_v * proj_cur) * (hist_v * proj_hist);
    XMFLOAT4X4 a;
    XMStoreFloat4x4(&a, m);
    std::memcpy(out, &a, 64);
    for (int i = 0; i < 16; ++i)
        if (!std::isfinite(out[i])) return false;
    return true;
}

inline void pick_slots(const State& st, uint32_t w, uint32_t h, int64_t now, int64_t max_age, int& h0, int& h1) {
    h0 = -1;
    h1 = -1;
    if (st.head < 0 || st.head >= 3) return;
    const int c0 = st.head;
    const int c1 = (st.head + 2) % 3;
    auto ok = [&](int idx) {
        const Entry& e = st.entries[idx];
        return e.valid && e.color && e.mask && e.w == w && e.h == h && e.qpc > 0 && now >= e.qpc && (now - e.qpc) <= max_age;
    };
    if (ok(c0)) h0 = c0;
    if (ok(c1)) {
        if (h0 < 0) h0 = c1;
        else h1 = c1;
    }
}

inline void bind_srvs(const State& st, bool enable, uint32_t w, uint32_t h, UINT base, int64_t now, int& h0, int& h1) {
    h0 = -1;
    h1 = -1;
    if (enable) pick_slots(st, w, h, now, qpc_freq() * 180 / 1000, h0, h1);
    const Entry* e0 = (h0 >= 0) ? &st.entries[h0] : nullptr;
    const Entry* e1 = (h1 >= 0) ? &st.entries[h1] : nullptr;
    write_srv(base + kBlitSrv + 10, e0 ? e0->color.Get() : nullptr, e0 ? e0->color_fmt : DXGI_FORMAT_R8G8B8A8_UNORM);
    write_srv(base + kBlitSrv + 11, e0 ? e0->mask.Get() : nullptr, kMaskFormat);
    write_srv(base + kBlitSrv + 12, e1 ? e1->color.Get() : nullptr, e1 ? e1->color_fmt : DXGI_FORMAT_R8G8B8A8_UNORM);
    write_srv(base + kBlitSrv + 13, e1 ? e1->mask.Get() : nullptr, kMaskFormat);
}

inline void write_matrices(float* dst, const State& st, const CamParams& c, const View& v, bool enable, int h0, int h1) {
    if (!dst) return;
    if (!enable) {
        dst[96] = dst[97] = dst[98] = dst[99] = 0.0f;
        return;
    }
    View sv = v;
    const float ws = cp_engine::warp_scale();
    if (ws < 0.999f) {
        const float ly = c.base.ok ? c.base.cp_lead_yaw : 0.0f;
        const float lp = c.base.ok ? c.base.cp_lead_pitch : 0.0f;
        sv.yaw = -ly + (sv.yaw + ly) * ws;
        sv.pitch = -lp + (sv.pitch + lp) * ws;
        for (float& e : sv.eye) e *= ws;
    }
    float m0[16]{}, m1[16]{};
    const bool ok0 = (h0 >= 0) && build_hist_matrix(m0, c, sv, st.entries[h0]);
    const bool ok1 = (h1 >= 0) && build_hist_matrix(m1, c, sv, st.entries[h1]);
    if (ok0) std::memcpy(dst + 64, m0, 64);
    if (ok1) std::memcpy(dst + 80, m1, 64);
    dst[96] = ok0 ? 1.0f : 0.0f;
    dst[97] = ok1 ? 1.0f : 0.0f;
    dst[98] = 1.0f;
    dst[99] = 0.0f;
}

inline void clear_matrices(float* dst) {
    if (!dst) return;
    dst[96] = dst[97] = dst[98] = dst[99] = 0.0f;
}

inline void record(ID3D12GraphicsCommandList* L, State& st, ID3D12Resource* src_color,
                   ID3D12Resource* src_mask, uint32_t w, uint32_t h, DXGI_FORMAT fmt,
                   const CamParams& cam, uint32_t sl_index, int64_t now) {
    if (!L || !src_color || !src_mask || !cam.base.ok || w == 0 || h == 0) return;
    if (sl_index == st.last_sl && st.head >= 0 && (now - st.entries[st.head].qpc) < qpc_freq() / 20) return;
    const DXGI_FORMAT cf = typed_format(src_color->GetDesc().Format);
    const int write_idx = (st.head < 0) ? 0 : ((st.head + 1) % 3);
    Entry& dst = st.entries[write_idx];
    if (!dst.color || !dst.mask || dst.w != w || dst.h != h || dst.color_fmt != cf) {
        dst.valid = false;
        dst.color = make_texture(w, h, cf, D3D12_RESOURCE_FLAG_NONE, kAllSrv, L"CP2077 gun hist color");
        dst.mask = make_texture(w, h, kMaskFormat, D3D12_RESOURCE_FLAG_NONE, kAllSrv, L"CP2077 gun hist mask");
        if (!dst.color || !dst.mask) return;
        dst.w = w;
        dst.h = h;
        dst.color_fmt = cf;
    }
    D3D12_RESOURCE_BARRIER pre[4]{};
    pre[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    pre[0].Transition = {src_color, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, kNpsr, D3D12_RESOURCE_STATE_COPY_SOURCE};
    pre[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    pre[1].Transition = {src_mask, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, kAllSrv, D3D12_RESOURCE_STATE_COPY_SOURCE};
    pre[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    pre[2].Transition = {dst.color.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, kAllSrv, D3D12_RESOURCE_STATE_COPY_DEST};
    pre[3].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    pre[3].Transition = {dst.mask.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, kAllSrv, D3D12_RESOURCE_STATE_COPY_DEST};
    L->ResourceBarrier(4, pre);
    L->CopyResource(dst.color.Get(), src_color);
    L->CopyResource(dst.mask.Get(), src_mask);
    D3D12_RESOURCE_BARRIER post[4]{};
    post[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    post[0].Transition = {src_color, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_SOURCE, kNpsr};
    post[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    post[1].Transition = {src_mask, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_SOURCE, kAllSrv};
    post[2].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    post[2].Transition = {dst.color.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, kAllSrv};
    post[3].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    post[3].Transition = {dst.mask.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, kAllSrv};
    L->ResourceBarrier(4, post);
    dst.cam = cam;
    dst.qpc = now;
    dst.valid = true;
    st.head = write_idx;
    st.last_sl = sl_index;
}

}  // namespace cp_gun_fill
