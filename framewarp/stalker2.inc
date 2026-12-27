// Process identification is cached. No UE object access or game memory offsets.
bool stalker2_active() {
    if (!g_settings.stalker2_enhancements) return false;
    static const bool result = [] {
        wchar_t path[32768];
        const DWORD size = GetModuleFileNameW(nullptr, path, 32768);
        if (!size || size >= 32768) return false;
        const auto* slash = std::wcsrchr(path, L'\\');
        return stalker2::matches(slash ? slash + 1 : path);
    }();
    return result;
}

struct StalkerUiStats {
    std::atomic<unsigned> live{0}, temporary{0}, unindexed{0}, no_list{0},
        inactive{0}, rejected{0}, saved{0}, selected{0};
};

StalkerUiStats s2_alpha, s2_color;

void observe_stalker_ui(const SlTag& t, TagRing& ring) {
    auto& stats = t.type == 69 ? s2_alpha : s2_color;
    auto& count = t.until_present ? stats.live : stats.temporary;
    const unsigned n = count.fetch_add(1, std::memory_order_relaxed) + 1;
    const char* result = "live";
    if (!t.has_index) {
        ++stats.unindexed;
        result = "no token";
    } else if (t.until_present) {
        store_tag(ring, t);
    } else if (!t.list) {
        ++stats.no_list;
        result = "no list";
    } else if (g_settings.present_mode || !saving_fg_tags()) {
        ++stats.inactive;
        result = "FG inactive";
    } else if (snapshot_fg_tag(ring, t)) {
        ++stats.saved;
        result = "snapshot";
    } else {
        ++stats.rejected;
        result = "unsupported or busy";
    }
    if (n == 1 || n % 600 == 0) {
        const auto d = t.resource->GetDesc();
        logf(Log::info, "STALKER2 UI type=%u token=%u %llux%u format=%d state=0x%X %s result=%s totals live=%u temporary=%u unindexed=%u no_list=%u inactive=%u rejected=%u saved=%u selected=%u",
             t.type, t.index, static_cast<unsigned long long>(d.Width), d.Height, int(d.Format),
             unsigned(t.state), t.until_present ? "live" : "temporary", result,
             stats.live.load(), stats.temporary.load(), stats.unindexed.load(), stats.no_list.load(),
             stats.inactive.load(), stats.rejected.load(), stats.saved.load(), stats.selected.load());
    }
}
