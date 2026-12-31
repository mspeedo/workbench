"""Final integration against the pinned source, after the game-specific adapters."""

# The mapped matrix is immutable from ExecuteCommandLists until its slot fence completes.
# Keep the separate presenter thread and its queue/resource lifetime locks.
def remove_block(begin, end):
    src = Path("src/warp.cpp").read_text(encoding="utf-8")
    a = src.index(begin)
    warp(src[a:src.index(end, a)], "")

remove_block("bool latch_slot(", "HANDLE start_thread(")
remove_block("void start_latch()", "// -----")
remove_block("// Late-latch thread:", "// How far back the presenter aims")
warp("    stop_latch();\n", "")
warp("    start_latch();\n", "")
warp("        s.target = 0;\n", "")
warp("    std::mutex cam_mutex;\n    CamParams cam;\n    GameTarget target;\n    std::atomic<bool> active{false};          // the latch thread keeps the matrix current\n", "")
remove_block("    std::mutex cam_mutex;", "    int64_t submitted = 0;")
for obj, indent, state in [
    ("s", "    ", "s.cam = cam;\n        s.target = target;"),
    ("ps", "        ", "ps.cam = shown.cam;\n            ps.target = due;"),
]:
    prefix = indent + "{\n" + indent + "    std::lock_guard<std::mutex> lock(" + obj + ".cam_mutex);\n"
    warp(prefix + indent + "    " + obj + ".active = false;\n" + indent + "}\n", "")
    src = Path("src/warp.cpp").read_text(encoding="utf-8")
    a = src.index(prefix + indent + "    " + state)
    warp(src[a:src.index("\n" + indent + "}", a) + len(indent) + 2], indent + obj + ".fence_value = value;")
src = Path("src/warp.cpp").read_text(encoding="utf-8")
assert src.count("        s.active = false;\n") == 3
src = src.replace("        s.active = false;\n", "")
src = src.replace("g_pres_latch_mutex", "g_pres_resource_mutex").replace(
    "held by the latch thread while it reads presenter slots, and while they change", "protects presenter fence lifetime")
assert all(key not in src for key in ("latch_slot(", "latch_once(", "g_latch_thread", "cam_mutex", "wake_latch("))
Path("src/warp.cpp").write_text(src, encoding="utf-8")

# Camera decoding. Transform only local copies, never the application's constants.
edit("hooks.cpp", "    std::memcpy(p, in_p, sizeof(p));",
     """    std::memcpy(p, in_p, sizeof(p));
    const bool normalized = sl_tag::remap_projection(p, w);""")
edit("hooks.cpp", "        float wt[16];", """        if (normalized) return false; // remapped views already have row-vector layout
        float wt[16];""")
edit("hooks.cpp", "    ++g_info.sl_constants_calls;", "    sl_tag::remap_projection(proj);\n    ++g_info.sl_constants_calls;")

# Legacy slSetTag has no frame ID. Keep only a batch number on retained tags.
edit("warp.h", "struct SlTag {", "struct SlTag {\n    uint64_t legacy_batch = 0;")
edit("warp.h", "    void on_sl_tag(const SlTag& tag);", """    void on_sl_tag(const SlTag& tag);
    void pair_legacy_tags(uint64_t batch, uint64_t present, uint32_t index);""")
warp("struct TagEntry {", "struct TagEntry {\n    uint64_t legacy_batch = 0;")
warp("    e.has_index = t.has_index;", "    e.legacy_batch = t.legacy_batch;\n    e.has_index = t.has_index;")
warp("void Warp::on_sl_tag(const SlTag& t) {", """void Warp::pair_legacy_tags(uint64_t batch, uint64_t present, uint32_t index) {
    std::lock_guard<std::mutex> lock(g_tags_mutex);
    if (!batch || present != g_presents.load()) return;
    for (TagRing* ring : {&g_tags_depth, &g_tags_hudless}) {
        TagEntry* match = nullptr;
        bool ambiguous = false;
        for (auto& e : ring->e) {
            if (!e.res || e.has_index || e.legacy_batch != batch || e.present != present) continue;
            if (match && match->res.Get() != e.res.Get()) ambiguous = true;
            if (!match || e.qpc > match->qpc) match = &e;
        }
        if (match && !ambiguous) {
            match->index = index;
            match->has_index = true;
        }
    }
}

void Warp::on_sl_tag(const SlTag& t) {""")
# Preserve the non-FG picker's original treatment of unnumbered textures.
warp("        if (by_index && e.has_index && e.index == index) {",
     "        if (by_index && e.has_index && !e.legacy_batch && e.index == index) {")
warp("        if (!e.res || !e.has_index || (scene_tag && e.scene_tag != scene_tag)) continue;",
     """        if (!e.res || !e.has_index || (scene_tag && e.scene_tag != scene_tag)) continue;
        if (e.legacy_batch && !sl_tag::usable_in_group(e.legacy_batch, place, e.present, g_presents.load(std::memory_order_relaxed))) continue;""")
warp("            if (match < 0 || e.qpc > ring.e[match].qpc) match = k;  // (tagged again: the newest)",
"""            // Explicit tokens win even when a legacy texture was tagged later.
            if (match < 0 || sl_tag::prefer_tag(e.legacy_batch, e.qpc, ring.e[match].legacy_batch, ring.e[match].qpc)) match = k;""")
edit("hooks.cpp", """uint32_t viewport_id(const void* viewport) {
    uint32_t v = 0;""", """thread_local sl_tag::LegacyBatch pending_tags;
std::atomic<uint64_t> next_batch{0};
uint32_t viewport_id(const void* viewport) {
    uint32_t v = ~0u;""")
edit("hooks.cpp", "    if (b && guid_is(b, 0x171b6435, 0x9b3c, 0x4fc8, kViewportD4)) safe_read(b + 32, &v, 4);",
     "    if (!b || !guid_is(b, 0x171b6435, 0x9b3c, 0x4fc8, kViewportD4) || !safe_read(b + 32, &v, 4)) return ~0u;")
edit("hooks.cpp", "    handle_tags(tags, count, cmd, false, 0);",
"""    const auto vp = viewport_id(viewport);
    if (vp == ~0u || !g_settings.enabled || !g_settings.fg_support || g_settings.cp_hud || !tags || !count || count > 64) {
        pending_tags = {};
    } else {
        const auto now = qpc_now();
        const auto present = g_warp.present_count();
        if (!pending_tags.matches(vp, present, now, qpc_freq()))
            pending_tags = {next_batch.fetch_add(1, std::memory_order_relaxed)+1, present, vp, now};
    }
    handle_tags(tags, count, cmd, false, 0);""")
edit("hooks.cpp", "    handle_tags(tags, count, cmd, has_index, index);",
     "    pending_tags = {};\n    handle_tags(tags, count, cmd, has_index, index);")
edit("hooks.cpp", "        t.has_index = has_index;", """        if (!has_index && t.until_present && (type == kBufferTypeDepth || type == kBufferTypeHudless))
            t.legacy_batch = pending_tags.id;
        t.has_index = has_index;""")
edit("hooks.cpp", "std::atomic<uint32_t> g_main_viewport{~0u};",
     "std::mutex viewport_mutex;\nsl_tag::MainViewport main_view;")
edit("hooks.cpp", "void handle_constants(const void* values, const void* frame, const void* viewport) {",
"""void handle_constants(const void* values, const void* frame, const void* viewport) {
    const auto batch = pending_tags;
    pending_tags = {};""")
edit("hooks.cpp", """    // The first viewport with constants is the game's main view.
    const uint32_t vp = viewport_id(viewport);
    uint32_t none = ~0u;
    g_main_viewport.compare_exchange_strong(none, vp);
    if (g_main_viewport.load() != vp) return;""", "    const uint32_t vp = viewport_id(viewport);")
edit("hooks.cpp", "    sl_tag::remap_projection(proj);", """    sl_tag::remap_projection(proj);
    {
        if (!std::isfinite(proj[0]) || !std::isfinite(proj[5]) ||
            std::fabs(proj[0]) <= .05f || std::fabs(proj[5]) <= .05f) return;
        std::lock_guard<std::mutex> guard(viewport_mutex);
        if (!main_view.accept(vp == ~0u ? 0u : vp, qpc_now(), qpc_freq())) return;
    }""")
edit("hooks.cpp", "    camera::on_constants(c);\n\n    static std::atomic<int> logged", """    if (batch.id && c.has_index && c.orientation_ok && c.vfov > .05f && c.vfov < 3.f &&
        c.aspect > .1f && c.aspect < 16.f && c.clip_ok && flags[2] == 0 &&
        batch.matches(vp, c.present, c.qpc, qpc_freq()))
        g_warp.pair_legacy_tags(batch.id, c.present, c.index);
    camera::on_constants(c);

    static std::atomic<int> logged""")

edit("warp.h", """// camera rotation the mouse has reached by the time the GPU runs the warp. The camera matrix buffer is
// rewritten every half millisecond until then. For small corrections the add-on can also supply the""",
"""// camera rotation sampled before submission. The slot matrix remains immutable until GPU completion.
// For small corrections the add-on can also supply the""")
warp("""// The presenter latches at max(now, due). After the deadline even an interpolated target moves
// on every update. Keep latching if recent queue waits suggest the GPU may miss that deadline.""",
     "// Choose between a fixed target and sampling at submission based on the refresh deadline.")

# Exercise the new ownership rule in the upstream composite harness.
edit("../tools/check_composite.cpp", """    slot.cam = a;
    slot.target = target;
    slot.fence_value = 7;
    slot.active = true;
    REQUIRE(latch_slot(slot, 6, start + dt, 0, 0));
    build_matrix(expected, a, v);
    REQUIRE(std::memcmp(matrix, expected, sizeof(matrix)) == 0);
    REQUIRE(!latch_slot(slot, 7, start + 2 * dt, 0, 0) && !slot.active);""",
"""    write_matrix_view(slot.matrix_ptr, a, game_view(start + dt, a, target, 0, 0));
    build_matrix(expected, a, v);
    REQUIRE(std::memcmp(matrix, expected, sizeof(matrix)) == 0);
    {
        float next_matrix[32]{};
        write_matrix_view(next_matrix, a, game_view(start + dt, a, target, 5, 0));
        REQUIRE(std::memcmp(next_matrix, matrix, sizeof(matrix)) != 0);
        REQUIRE(std::memcmp(matrix, expected, sizeof(matrix)) == 0);
    }""")
edit("../tools/check_composite.cpp", "    stop_latch();\n", "")
edit("../tools/check_composite.cpp", "gamepad, latch, mouse fallback", "gamepad, submission matrices, mouse fallback")
