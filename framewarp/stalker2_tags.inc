// Distinguish missing API calls from rejected batches and unusable resources.
// EvaluateFeature has an array of individual structure pointers, not a tag array.
struct S2Tags {
    std::atomic<unsigned> plain{0}, framed{0}, eval{0}, inline_tags{0},
        empty{0}, mismatch{0}, normalized{0}, invalid{0}, guid{0}, stride{0}, resource{0}, valid{0}, textures{0};
};
S2Tags s2_tags;

bool s2_tag(const uint8_t* p) {
    return p && guid_is(p,0x4c6a5aad,0xb445,0x496c,kResourceTagD4);
}

void s2_evaluate(uint32_t feature, const void* input_array, uint32_t count) {
    if (!g_settings.stalker2_enhancements || !stalker2::enabled()) return;
    const auto n=++s2_tags.eval;
    if (n==1) logf(Log::info,"STALKER2 slEvaluateFeature: feature=%u inputs=%u",feature,count);
    if (!input_array || count>64) return;
    const auto* inputs=static_cast<const uint8_t*>(input_array);
    for (uint32_t i=0;i<count;++i) {
        const uint8_t* tag=nullptr;
        if (!safe_read(inputs+i*sizeof(tag),&tag,sizeof(tag)) || !s2_tag(tag)) continue;
        ++s2_tags.inline_tags;
        uint32_t type=0,life=0;
        if (!safe_read(tag+40,&type,4) || !safe_read(tag+44,&life,4) || type>=128) continue;
        static std::atomic<uint64_t> seen[2]{};
        const uint64_t bit=1ull<<(type&63);
        if (!(seen[type>>6].fetch_or(bit,std::memory_order_relaxed)&bit))
            logf(Log::info,"STALKER2 inline tag: feature=%u type=%u (%s) lifetime=%u",feature,type,tag_name(type),life);
    }
}
