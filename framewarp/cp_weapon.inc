// Cyberpunk 2077 2.51 live weapon & hand 3D bounding box tracker (Option A).
// Hook target (AnimPoseApply +0x38AC3B0) and anim::Rig / pose buffer layout
// adapted from dariulone/cyberpunk-vr-port (MIT) and RED4ext.SDK.
namespace weapon {

constexpr uint64_t kBoneCamCtrl = 0xFBD24A5F775921C8ull;     // Torso_fppCamera_Control_GRP
constexpr uint64_t kBoneCamAim = 0x5666FFD42C359527ull;      // Torso_fppCamera_Aim_JNT
constexpr uint64_t kBoneHead = 0x351C13D86108CCE3ull;        // Head
constexpr uint64_t kBoneRightHand = 0x72C5E9C494E11400ull;   // RightHand
constexpr uint64_t kBoneLeftHand = 0xA2816D69C30A21E1ull;    // LeftHand
constexpr uint64_t kBoneRightFore = 0x928684C19BA3EC1Full;   // RightForeArm
constexpr uint64_t kBoneLeftFore = 0xAF6C21B281382FF0ull;    // LeftForeArm
constexpr uint64_t kBoneWeaponR = 0x21D7958F3E2BC499ull;     // WeaponRight
constexpr uint64_t kBoneWeaponL = 0x8D4BA6407624A62Cull;     // WeaponLeft

constexpr uint64_t kWeaponMarkers[26] = {
    0x9CCA7FBEBF31F119ull,  // fx_muzzle
    0x8AB3195B996C530Cull,  // muzzle
    0x8ECE059AD360B651ull,  // barrel
    0x05E1AD671457EA90ull,  // receiver
    0xC73878FA36B6EAC3ull,  // magazine
    0xFB53B37243DBDA2Dull,  // grip
    0x4B53D6ABBC677791ull,  // blade
    0xB0E98274F73D4429ull,  // WeaponRoot
    0xC1074FFBE7EFE44Bull,  // scope
    0x45214EAD76DC0CF5ull,  // stock
    0xF034EE5C58A805C3ull,  // trigger
    0xCD32DA9BC6B254C6ull,  // bolt
    0xD4B1D26BA7ABC506ull,  // slide
    0x4F51F7AE1EF2137Aull,  // gun_root
    0x613EA1673CE5A16Eull,  // weapon_root
    0xD14E91242BE79747ull,  // magazine_01
    0x5E89A641A5686A4Dull,  // barrel_01
    0xCF729AD2D11DE69Cull,  // jnt_barrel
    0xCF9409EAC54DB57Dull,  // jnt_muzzle
    0x55D0C9ACA9FA9CF5ull,  // jnt_receiver
    0x641DE006238C2136ull,  // jnt_magazine
    0xFF9776399BE06A6Cull,  // jnt_scope
    0xD30ED0538FDF2D31ull,  // Barrel
    0xC9A0EC6A8BA90DECull,  // Muzzle
    0x752F979BA5E52E70ull,  // Receiver
    0x7D61376257220DABull,  // Scope
};

using AnimPoseFn = void* (*)(void*, void*, void*, unsigned int);
AnimPoseFn g_orig_anim_pose = nullptr;
std::atomic<bool> g_hooked{false};
std::atomic<bool> g_enabled{false};

// Lock-free negative cache for NPC/prop rigs (1 ns rejection on hot path).
std::atomic<uintptr_t> g_ignored[128]{};
inline unsigned rig_slot(uintptr_t addr) { return unsigned((addr * 0x9E3779B97F4A7C15ull) >> 57); }

struct Vec3f { float x, y, z; };
struct Quatf { float x, y, z, w; };

inline Quatf qmul(Quatf a, Quatf b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

inline Quatf qnorm(Quatf q) {
    const float l2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!(l2 > 1e-12f)) return {0.0f, 0.0f, 0.0f, 1.0f};
    const float inv = 1.0f / std::sqrt(l2);
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

inline Vec3f qrot(Quatf q, Vec3f v) {
    const float tx = 2.0f * (q.y * v.z - q.z * v.y);
    const float ty = 2.0f * (q.z * v.x - q.x * v.z);
    const float tz = 2.0f * (q.x * v.y - q.y * v.x);
    return {
        v.x + q.w * tx + (q.y * tz - q.z * ty),
        v.y + q.w * ty + (q.z * tx - q.x * tz),
        v.z + q.w * tz + (q.x * ty - q.y * tx),
    };
}

inline bool finite3(Vec3f v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Target bone slots inside PlayerRig::chain.
enum TargetIdx : int {
    kTgtCam = 0,
    kTgtRHand,
    kTgtLHand,
    kTgtRFore,
    kTgtLFore,
    kTgtRWeap,
    kTgtLWeap,
    kTgtCount
};

struct PlayerRig {
    uintptr_t rig_addr = 0;
    uint32_t num_bones = 0;
    int chain_count = 0;
    int16_t chain_bone[64]{};    // sorted ascending rig bone indices
    int8_t chain_parent[64]{};   // index into chain_bone (-1 if root)
    int8_t target_pos[kTgtCount]{};  // index into chain_bone (-1 if absent)
};

struct WeaponRigEntry {
    uintptr_t rig_addr = 0;
    Vec3f bmin{0, 0, 0};
    Vec3f bmax{0, 0, 0};
    float length = 0.0f;
    int64_t last_seen_qpc = 0;
    unsigned evidence = 0;
};

struct LivePose {
    Vec3f cam{};
    Vec3f pts[kTgtCount]{};
    bool has_pt[kTgtCount]{};
    Quatf r_weap_rot{0, 0, 0, 1};
    int64_t qpc = 0;
};

std::mutex g_lock;
std::atomic<uintptr_t> g_player_rig_addr{0};
PlayerRig g_player_rig{};
WeaponRigEntry g_weapon_cache[32]{};
int g_weapon_cache_count = 0;
uintptr_t g_selected_weapon = 0; // guarded by g_lock
LivePose g_live_pose{};
std::atomic<float> g_last_zmax{0.0f};
std::atomic<float> g_last_weap_len{0.0f};
std::atomic<bool> g_last_holstered{false};
std::atomic<bool> g_last_active{false};
float g_last_box[4]{0.0f, 0.0f, 1.0f, 1.0f};

// Classify an unseen rig pointer inside SEH (no C++ destructors in frame).
// Returns: 0 = ignore, 1 = player rig, 2 = weapon rig.
int classify_rig_seh(const uint8_t* rig, PlayerRig* out_player, WeaponRigEntry* out_weapon) {
    __try {
        const uint32_t n = *reinterpret_cast<const uint32_t*>(rig + abi::rigBoneCount);
        const uint64_t* names = *reinterpret_cast<const uint64_t* const*>(rig + abi::rigBoneNames);
        if (!names || n < 2 || n > 2048) return 0;

        if (n >= 16) {
            int cam_ctrl = -1, cam_aim = -1, head = -1;
            int rh = -1, lh = -1, rf = -1, lf = -1, rw = -1, lw = -1;
            for (uint32_t i = 0; i < n; ++i) {
                const uint64_t h = names[i];
                if (h == kBoneCamCtrl) cam_ctrl = int(i);
                else if (h == kBoneCamAim) cam_aim = int(i);
                else if (h == kBoneHead) head = int(i);
                else if (h == kBoneRightHand) rh = int(i);
                else if (h == kBoneLeftHand) lh = int(i);
                else if (h == kBoneRightFore) rf = int(i);
                else if (h == kBoneLeftFore) lf = int(i);
                else if (h == kBoneWeaponR) rw = int(i);
                else if (h == kBoneWeaponL) lw = int(i);
            }
            const int cam = cam_ctrl >= 0 ? cam_ctrl : (cam_aim >= 0 ? cam_aim : head);
            if (cam >= 0 && rh >= 0 && (cam_ctrl >= 0 || cam_aim >= 0)) {
                const int16_t* parents = *reinterpret_cast<const int16_t* const*>(rig + abi::rigParents);
                if (!parents) return 0;
                PlayerRig pr{};
                pr.rig_addr = uintptr_t(rig);
                pr.num_bones = n;
                const int targets[kTgtCount] = {cam, rh, lh, rf, lf, rw, lw};
                // Collect unique ancestor bones for all target bones.
                for (int t = 0; t < kTgtCount; ++t) {
                    int b = targets[t];
                    int depth = 0;
                    while (b >= 0 && uint32_t(b) < n && depth < 32) {
                        bool exists = false;
                        for (int k = 0; k < pr.chain_count; ++k) {
                            if (pr.chain_bone[k] == int16_t(b)) { exists = true; break; }
                        }
                        if (!exists) {
                            if (pr.chain_count >= 64) break;
                            pr.chain_bone[pr.chain_count++] = int16_t(b);
                        }
                        const int16_t p = parents[b];
                        if (p < 0 || p >= b) break;
                        b = p;
                        ++depth;
                    }
                }
                // Insertion sort ascending so parents always precede children.
                for (int i = 1; i < pr.chain_count; ++i) {
                    const int16_t key = pr.chain_bone[i];
                    int j = i - 1;
                    while (j >= 0 && pr.chain_bone[j] > key) {
                        pr.chain_bone[j + 1] = pr.chain_bone[j];
                        --j;
                    }
                    pr.chain_bone[j + 1] = key;
                }
                for (int i = 0; i < pr.chain_count; ++i) {
                    const int16_t p = parents[pr.chain_bone[i]];
                    pr.chain_parent[i] = -1;
                    if (p >= 0) {
                        for (int k = 0; k < i; ++k) {
                            if (pr.chain_bone[k] == p) { pr.chain_parent[i] = int8_t(k); break; }
                        }
                    }
                }
                for (int t = 0; t < kTgtCount; ++t) {
                    pr.target_pos[t] = -1;
                    for (int k = 0; k < pr.chain_count; ++k) {
                        if (pr.chain_bone[k] == int16_t(targets[t])) { pr.target_pos[t] = int8_t(k); break; }
                    }
                }
                *out_player = pr;
                return 1;
            }
        }

        if (n <= 160) {
            // Distinguish a complete rig from a scope/magazine sub-rig.
            bool root = false, body = false, muzzle = false, accessory = false;
            for (uint32_t i = 0; i < n; ++i) {
                const uint64_t h = names[i];
                for (unsigned j = 0; j < 26; ++j) {
                    if (h != kWeaponMarkers[j]) continue;
                    switch (j) {
                    case 7: case 13: case 14: root = true; break;
                    case 3: case 5: case 6: case 10: case 19: case 24: body = true; break;
                    case 0: case 1: case 2: case 16: case 17: case 18: case 22: case 23:
                        muzzle = true; break;
                    default: accessory = true; break;
                    }
                    break;
                }
            }
            if (!root && !body && !muzzle && !accessory) return 0;

            WeaponRigEntry we{};
            we.evidence = 2u * unsigned(root) + 2u * unsigned(body) + unsigned(muzzle);
            we.rig_addr = uintptr_t(rig);
            const uint8_t* ref_ms = *reinterpret_cast<const uint8_t* const*>(rig + abi::rigRefMS);
            const uint32_t ref_n = *reinterpret_cast<const uint32_t*>(rig + abi::rigRefMSCount);
            bool any = false;
            Vec3f mn{0, 0, 0}, mx{0, 0, 0};
            if (ref_ms && ref_n > 0 && ref_n <= 256) {
                for (uint32_t i = 0; i < ref_n; ++i) {
                    float p[3];
                    std::memcpy(p, ref_ms + size_t(i) * abi::boneStride, sizeof(p));
                    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) continue;
                    if (std::fabs(p[0]) > 2.0f || std::fabs(p[1]) > 2.0f || std::fabs(p[2]) > 2.0f) continue;
                    if (!any) {
                        mn = mx = {p[0], p[1], p[2]};
                        any = true;
                    } else {
                        if (p[0] < mn.x) mn.x = p[0];
                        if (p[1] < mn.y) mn.y = p[1];
                        if (p[2] < mn.z) mn.z = p[2];
                        if (p[0] > mx.x) mx.x = p[0];
                        if (p[1] > mx.y) mx.y = p[1];
                        if (p[2] > mx.z) mx.z = p[2];
                    }
                }
            }
            if (!any) {
                mn = {-0.05f, -0.05f, -0.05f};
                mx = {0.05f, 0.35f, 0.12f};
            }
            we.bmin = mn;
            we.bmax = mx;
            const float dx = mx.x - mn.x, dy = mx.y - mn.y, dz = mx.z - mn.z;
            we.length = std::sqrt(dx * dx + dy * dy + dz * dz);
            *out_weapon = we;
            return 2;
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool read_player_pose_seh(void* a2, unsigned int a4, const PlayerRig& pr, LivePose* out_pose) {
    __try {
        void* pose_desc = reinterpret_cast<void**>(a2)[abi::poseDescArg];
        if (!pose_desc) return false;
        const uint8_t* bone_buf = reinterpret_cast<const uint8_t* const*>(pose_desc)[0];
        const uint32_t slots = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(pose_desc) + abi::poseSlots);
        if (!bone_buf || slots < 32 || slots > 4096) return false;

        const uint8_t* six = reinterpret_cast<const uint8_t* const*>(a2)[abi::poseRemapArg];
        const uint32_t* remap = six ? *reinterpret_cast<const uint32_t* const*>(six + abi::remapData) : nullptr;
        const uint16_t* rcnt = six ? *reinterpret_cast<const uint16_t* const*>(six + abi::remapCounts) : nullptr;
        const uint32_t rn = (rcnt && a4 < 8) ? rcnt[a4] : 0u;

        // Build slot map for our small chain (<= 64 bones).
        int32_t dst_slot[64];
        for (int i = 0; i < pr.chain_count; ++i) dst_slot[i] = -1;
        if (remap && rn > 0 && rn <= 4096) {
            for (uint32_t e = 0; e < rn; ++e) {
                const uint32_t src = remap[e * 2];
                const uint32_t dst = remap[e * 2 + 1];
                if (dst >= slots) continue;
                for (int i = 0; i < pr.chain_count; ++i) {
                    if (uint32_t(pr.chain_bone[i]) == src) {
                        dst_slot[i] = int32_t(dst);
                        break;
                    }
                }
            }
        } else if (slots >= pr.num_bones) {
            for (int i = 0; i < pr.chain_count; ++i) dst_slot[i] = pr.chain_bone[i];
        } else {
            return false;
        }

        // Must have camera + right hand present in this pose pass.
        const int cam_i = pr.target_pos[kTgtCam];
        const int rh_i = pr.target_pos[kTgtRHand];
        if (cam_i < 0 || rh_i < 0 || dst_slot[cam_i] < 0 || dst_slot[rh_i] < 0) return false;

        Vec3f mpos[64]{};
        Quatf mrot[64]{};
        bool valid[64]{};
        for (int i = 0; i < pr.chain_count; ++i) {
            const int32_t sl = dst_slot[i];
            if (sl < 0) continue;
            const uint8_t* ptr = bone_buf + size_t(sl) * abi::boneStride;
            Vec3f lp{};
            Quatf lr{};
            std::memcpy(&lp, ptr, sizeof(lp));
            std::memcpy(&lr, ptr + abi::boneRot, sizeof(lr));
            if (!finite3(lp)) continue;
            lr = qnorm(lr);
            const int8_t pi = pr.chain_parent[i];
            if (pi >= 0 && valid[pi]) {
                const Vec3f r = qrot(mrot[pi], lp);
                mpos[i] = {mpos[pi].x + r.x, mpos[pi].y + r.y, mpos[pi].z + r.z};
                mrot[i] = qnorm(qmul(mrot[pi], lr));
            } else {
                mpos[i] = lp;
                mrot[i] = lr;
            }
            valid[i] = true;
        }
        if (!valid[cam_i] || !valid[rh_i]) return false;

        // Sanity check: right hand must be within 2.0 m of camera in model space.
        const Vec3f d = {mpos[rh_i].x - mpos[cam_i].x, mpos[rh_i].y - mpos[cam_i].y, mpos[rh_i].z - mpos[cam_i].z};
        if (d.x * d.x + d.y * d.y + d.z * d.z > 4.0f) return false;

        LivePose lp{};
        lp.cam = mpos[cam_i];
        for (int t = 0; t < kTgtCount; ++t) {
            const int ci = pr.target_pos[t];
            if (ci >= 0 && valid[ci]) {
                lp.pts[t] = mpos[ci];
                lp.has_pt[t] = true;
            }
        }
        const int rw_i = pr.target_pos[kTgtRWeap];
        if (rw_i >= 0 && valid[rw_i]) lp.r_weap_rot = mrot[rw_i];
        *out_pose = lp;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

const uint8_t* read_rig_ptr_seh(void* a1) {
    __try {
        return a1 ? reinterpret_cast<const uint8_t* const*>(a1)[abi::animRigArg] : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* hk_anim_pose_apply(void* a1, void* a2, void* a3, unsigned int a4) {
    void* const res = g_orig_anim_pose(a1, a2, a3, a4);
    if (!g_enabled.load(std::memory_order_relaxed) || !a1 || !a2) return res;

    const uint8_t* rig = read_rig_ptr_seh(a1);
    const uintptr_t rig_addr = uintptr_t(rig);
    if (!rig_addr) return res;

    // 1. Fast path: already-ignored NPC/prop rig (~1 ns).
    if (g_ignored[rig_slot(rig_addr)].load(std::memory_order_relaxed) == rig_addr) return res;

    // 2. Fast path: known player rig.
    if (rig_addr == g_player_rig_addr.load(std::memory_order_acquire)) {
        PlayerRig pr_copy{};
        {
            std::lock_guard<std::mutex> lk(g_lock);
            if (g_player_rig.rig_addr != rig_addr) return res;
            pr_copy = g_player_rig;
        }
        LivePose pose{};
        if (read_player_pose_seh(a2, a4, pr_copy, &pose)) {
            pose.qpc = qpc_now();
            std::lock_guard<std::mutex> lk(g_lock);
            g_live_pose = pose;
        }
        return res;
    }

    // 3. Check cached weapon rigs or classify newly seen rig.
    {
        std::lock_guard<std::mutex> lk(g_lock);
        for (int i = 0; i < g_weapon_cache_count; ++i) {
            if (g_weapon_cache[i].rig_addr == rig_addr) {
                g_weapon_cache[i].last_seen_qpc = qpc_now();
                return res;
            }
        }
    }

    PlayerRig pr{};
    WeaponRigEntry we{};
    const int kind = classify_rig_seh(rig, &pr, &we);
    if (kind == 0) {
        g_ignored[rig_slot(rig_addr)].store(rig_addr, std::memory_order_relaxed);
        return res;
    }
    if (kind == 1) {
        {
            std::lock_guard<std::mutex> lk(g_lock);
            if (g_player_rig.rig_addr && g_player_rig.rig_addr != rig_addr) {
                g_weapon_cache_count = 0;
                g_selected_weapon = 0;
            }
            g_player_rig = pr;
            g_player_rig_addr.store(rig_addr, std::memory_order_release);
        }
        logf(Log::info, "CP2077 weapon bounds: locked player rig (%u bones, %d chain bones)", pr.num_bones, pr.chain_count);
        LivePose pose{};
        if (read_player_pose_seh(a2, a4, pr, &pose)) {
            pose.qpc = qpc_now();
            std::lock_guard<std::mutex> lk(g_lock);
            g_live_pose = pose;
        }
    } else if (kind == 2) {
        std::lock_guard<std::mutex> lk(g_lock);
        const int64_t now = qpc_now();
        we.last_seen_qpc = now;
        bool found = false;
        for (int i = 0; i < g_weapon_cache_count; ++i) {
            if (g_weapon_cache[i].rig_addr == rig_addr) {
                g_weapon_cache[i].last_seen_qpc = now;
                found = true;
                break;
            }
        }
        if (!found) {
            const int idx = g_weapon_cache_count < 32 ? g_weapon_cache_count++ : (int(rig_slot(rig_addr)) & 31);
            g_weapon_cache[idx] = we;
        }
    }
    return res;
}

void install(const EngineImage& image) {
    if (!image.build || !image.build->animPose || !image.code(image.build->animPose, 16)) return;
    void* target = image.base + image.build->animPose;
    if (hooks::hook_function(target, reinterpret_cast<void*>(&hk_anim_pose_apply),
                             reinterpret_cast<void**>(&g_orig_anim_pose), "CP2077 anim_pose_apply")) {
        g_hooked.store(true, std::memory_order_release);
        logf(Log::info, "CP2077 engine: live weapon/hand rig bounds hook active (+0x%X)", image.build->animPose);
    }
}

void project_sphere(Vec3f pt, float rad, Vec3f cam, float sin_p, float cos_p,
                    float inv_2tx, float inv_2ty,
                    float& u0, float& v0, float& u1, float& v1, float& zmax, bool& any) {
    const float dx = pt.x - cam.x;
    const float dy = pt.y - cam.y;
    const float dz = pt.z - cam.z;
    const float cx = dx;
    const float cy = dy * cos_p + dz * sin_p;
    const float cz = -dy * sin_p + dz * cos_p;
    if (cy + rad <= 0.03f) return;
    const float ze = std::max(cy, 0.05f);
    const float cu = 0.5f + (cx / ze) * inv_2tx;
    const float cv = 0.5f - (cz / ze) * inv_2ty;
    const float du = (rad / ze) * inv_2tx;
    const float dv = (rad / ze) * inv_2ty;
    const float pu0 = cu - du, pu1 = cu + du;
    const float pv0 = cv - dv, pv1 = cv + dv;
    // Ignore spheres completely outside the screen frustum (e.g. holstered hands at sides).
    if (pu1 < 0.0f || pu0 > 1.0f || pv1 < 0.0f || pv0 > 1.0f) return;
    u0 = std::min(u0, std::clamp(pu0, 0.0f, 1.0f));
    v0 = std::min(v0, std::clamp(pv0, 0.0f, 1.0f));
    u1 = std::max(u1, std::clamp(pu1, 0.0f, 1.0f));
    v1 = std::max(v1, std::clamp(pv1, 0.0f, 1.0f));
    zmax = std::max(zmax, cy + rad);
    any = true;
}

// Returns true if live weapon bounds are active and valid (empty=true means holstered -> 0% protected).
bool compute(float vfov_rad, float aspect, float pitch_rad, float max_limit,
             float& out_u0, float& out_v0, float& out_u1, float& out_v1, float& out_zmax, bool& out_empty) {
    const bool want = g_hooked.load(std::memory_order_acquire) && g_settings.cp_hud && g_settings.cp_weapon_bounds &&
                      g_active_mode.load(std::memory_order_relaxed) == CamFirst;
    g_enabled.store(want, std::memory_order_relaxed);
    if (!want) {
        g_last_active.store(false, std::memory_order_relaxed);
        return false;
    }

    LivePose pose{};
    WeaponRigEntry aw{};
    bool has_aw = false;
    {
        std::lock_guard<std::mutex> lk(g_lock);
        pose = g_live_pose;
        const int64_t now = qpc_now(), hz = qpc_freq();
        const int64_t window = hz * 6 / 1000;
        int64_t latest = 0;
        for (int i = 0; i < g_weapon_cache_count; ++i) {
            const auto& e = g_weapon_cache[i];
            if (e.evidence && e.last_seen_qpc > latest) latest = e.last_seen_qpc;
        }
        cp_tracking::WeaponRank best{};
        for (int i = 0; i < g_weapon_cache_count; ++i) {
            const auto& e = g_weapon_cache[i];
            if (!e.evidence || !e.last_seen_qpc || latest-e.last_seen_qpc > window ||
                now-e.last_seen_qpc > hz*3/2) continue;
            const cp_tracking::WeaponRank candidate{e.last_seen_qpc, e.evidence,
                                                    e.rig_addr == g_selected_weapon, e.length};
            if (!has_aw || candidate.beats(best, window)) {
                best = candidate;
                aw = e;
                has_aw = true;
            }
        }
        g_selected_weapon = has_aw ? aw.rig_addr : 0;
    }
    if (pose.qpc == 0 || ms_since(pose.qpc) > 250.0) {
        if (pose.qpc != 0 && ms_since(pose.qpc) > 2000.0) {
            std::lock_guard<std::mutex> lk(g_lock);
            if (g_live_pose.qpc != 0 && ms_since(g_live_pose.qpc) > 2000.0) {
                for (auto& slot : g_ignored) slot.store(0, std::memory_order_relaxed);
                g_weapon_cache_count = 0;
                g_selected_weapon = 0;
                g_player_rig_addr.store(0, std::memory_order_release);
                g_player_rig.rig_addr = 0;
                g_live_pose.qpc = 0;
            }
        }
        g_last_active.store(false, std::memory_order_relaxed);
        return false;
    }

    const float fov = (vfov_rad > 0.1f && vfov_rad < 2.8f) ? vfov_rad : 1.22f;
    const float asp = (aspect > 0.3f && aspect < 5.0f) ? aspect : (16.0f / 9.0f);
    const float tan_y = std::tan(fov * 0.5f);
    const float tan_x = tan_y * asp;
    const float inv_2ty = 0.5f / tan_y;
    const float inv_2tx = 0.5f / tan_x;
    const float sin_p = std::sin(pitch_rad);
    const float cos_p = std::cos(pitch_rad);

    float u0 = 1.0f, v0 = 1.0f, u1 = 0.0f, v1 = 0.0f, zmax = 0.0f;
    bool any = false;

    auto add = [&](Vec3f pt, float r) {
        project_sphere(pt, r, pose.cam, sin_p, cos_p, inv_2tx, inv_2ty, u0, v0, u1, v1, zmax, any);
    };

    if (pose.has_pt[kTgtRHand]) add(pose.pts[kTgtRHand], 0.14f);
    if (pose.has_pt[kTgtLHand]) add(pose.pts[kTgtLHand], 0.14f);
    if (pose.has_pt[kTgtRFore]) add(pose.pts[kTgtRFore], 0.12f);
    if (pose.has_pt[kTgtLFore]) add(pose.pts[kTgtLFore], 0.12f);
    if (pose.has_pt[kTgtRHand] && pose.has_pt[kTgtRFore]) {
        add({0.5f * (pose.pts[kTgtRHand].x + pose.pts[kTgtRFore].x),
             0.5f * (pose.pts[kTgtRHand].y + pose.pts[kTgtRFore].y),
             0.5f * (pose.pts[kTgtRHand].z + pose.pts[kTgtRFore].z)}, 0.12f);
    }
    if (pose.has_pt[kTgtLHand] && pose.has_pt[kTgtLFore]) {
        add({0.5f * (pose.pts[kTgtLHand].x + pose.pts[kTgtLFore].x),
             0.5f * (pose.pts[kTgtLHand].y + pose.pts[kTgtLFore].y),
             0.5f * (pose.pts[kTgtLHand].z + pose.pts[kTgtLFore].z)}, 0.12f);
    }
    if (pose.has_pt[kTgtRWeap]) add(pose.pts[kTgtRWeap], 0.14f);
    if (pose.has_pt[kTgtLWeap]) add(pose.pts[kTgtLWeap], 0.12f);

    if (has_aw && pose.has_pt[kTgtRWeap]) {
        // Pad the weapon's local AABB for muzzle adapters/suppressors (along barrel axis)
        // and optics/scopes (above receiver).
        Vec3f mn = aw.bmin, mx = aw.bmax;
        const float ex = mx.x - mn.x, ey = mx.y - mn.y, ez = mx.z - mn.z;
        constexpr float kMuzzlePad = 0.24f;
        constexpr float kOpticPad = 0.16f;
        if (ey >= ex && ey >= ez) {
            mn.y -= 0.08f; mx.y += kMuzzlePad;
            mn.z -= 0.06f; mx.z += kOpticPad;
            mn.x -= 0.06f; mx.x += 0.06f;
        } else if (ex >= ey && ex >= ez) {
            mn.x -= 0.08f; mx.x += kMuzzlePad;
            mn.z -= 0.06f; mx.z += kOpticPad;
            mn.y -= 0.06f; mx.y += 0.06f;
        } else {
            mn.z -= 0.08f; mx.z += kMuzzlePad;
            mn.y -= 0.08f; mx.y += kOpticPad;
            mn.x -= 0.06f; mx.x += 0.06f;
        }
        const float xs[2] = {mn.x, mx.x};
        const float ys[2] = {mn.y, mx.y};
        const float zs[2] = {mn.z, mx.z};
        for (int ix = 0; ix < 2; ++ix)
            for (int iy = 0; iy < 2; ++iy)
                for (int iz = 0; iz < 2; ++iz) {
                    const Vec3f r = qrot(pose.r_weap_rot, {xs[ix], ys[iy], zs[iz]});
                    add({pose.pts[kTgtRWeap].x + r.x, pose.pts[kTgtRWeap].y + r.y, pose.pts[kTgtRWeap].z + r.z}, 0.12f);
                }
        g_last_weap_len.store(aw.length, std::memory_order_relaxed);
    } else if (any && pose.has_pt[kTgtRWeap]) {
        // Fallback when an equipped weapon rig is static or uses non-standard bone names
        // (e.g. iconic tech snipers like Rasetsu): infer barrel axis from WeaponRight -> LeftHand
        // for two-handed long guns, or project a compact pistol box along WeaponRight orientation.
        const Vec3f rw = pose.pts[kTgtRWeap];
        bool two_handed = false;
        if (pose.has_pt[kTgtLHand]) {
            const Vec3f lh = pose.pts[kTgtLHand];
            const float dx = lh.x - rw.x, dy = lh.y - rw.y, dz = lh.z - rw.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dist >= 0.16f && dist <= 0.85f) {
                two_handed = true;
                const float inv = 1.0f / dist;
                const Vec3f dir{dx * inv, dy * inv, dz * inv};
                const Vec3f up{0.0f, -sin_p, cos_p};
                const float total_len = dist + 0.90f;
                for (float d = 0.15f; d <= total_len + 0.01f; d += 0.25f) {
                    const Vec3f p{rw.x + dir.x * d, rw.y + dir.y * d, rw.z + dir.z * d};
                    add(p, 0.14f);
                    if (d <= dist + 0.35f)
                        add({p.x + up.x * 0.18f, p.y + up.y * 0.18f, p.z + up.z * 0.18f}, 0.12f);
                }
                g_last_weap_len.store(total_len, std::memory_order_relaxed);
            }
        }
        if (!two_handed) {
            const float xs[2] = {-0.07f, 0.07f};
            const float ys[2] = {-0.08f, 0.42f};
            const float zs[2] = {-0.06f, 0.16f};
            for (int ix = 0; ix < 2; ++ix)
                for (int iy = 0; iy < 2; ++iy)
                    for (int iz = 0; iz < 2; ++iz) {
                        const Vec3f r = qrot(pose.r_weap_rot, {xs[ix], ys[iy], zs[iz]});
                        add({rw.x + r.x, rw.y + r.y, rw.z + r.z}, 0.12f);
                    }
            g_last_weap_len.store(0.42f, std::memory_order_relaxed);
        }
    } else {
        g_last_weap_len.store(0.0f, std::memory_order_relaxed);
    }

    if (!any || u1 <= u0 || v1 <= v0 || zmax <= 0.04f) {
        out_u0 = 1.0f; out_v0 = 1.0f; out_u1 = 0.0f; out_v1 = 0.0f; out_zmax = 0.0f;
        out_empty = true;
        g_last_active.store(true, std::memory_order_relaxed);
        g_last_holstered.store(true, std::memory_order_relaxed);
        g_last_zmax.store(0.0f, std::memory_order_relaxed);
        return true;
    }

    const float cap = std::max(max_limit, 2.2f);
    out_u0 = u0; out_v0 = v0; out_u1 = u1; out_v1 = v1;
    out_zmax = std::clamp(zmax + 0.10f, 0.15f, cap);
    out_empty = false;
    g_last_active.store(true, std::memory_order_relaxed);
    g_last_holstered.store(false, std::memory_order_relaxed);
    g_last_zmax.store(out_zmax, std::memory_order_relaxed);
    g_last_box[0] = u0; g_last_box[1] = v0; g_last_box[2] = u1; g_last_box[3] = v1;
    return true;
}

}  // namespace weapon
