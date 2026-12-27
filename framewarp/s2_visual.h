#pragma once
#include <atomic>
#include <cstdint>

namespace r2w::s2visual {
enum Mode : unsigned { Normal, Highlight, Hide };
enum Group : unsigned { Weapon, ArmsA, ArmsB, Attachment, Shared, AdsA, AdsB, Count };
struct Rule {
    Group group;
    unsigned indices, first, targets;
    uint64_t vs, ps;
};
// Match the observed draw, never every use of a material. No dimensions so
// switching DLSS quality does not invalidate the selection.
inline constexpr Rule rules[] = {
    {Weapon,14007,0,7,0xf60409fa9de1d235ull,0x92f05dc79f6d5e24ull},
    {Weapon,14007,0,0,0xb5020325942f93c0ull,0x907ce08fd8dc00b6ull},
    {Weapon,5136,0,7,0xf60409fa9de1d235ull,0x92f05dc79f6d5e24ull},
    {Weapon,5136,0,0,0xb5020325942f93c0ull,0x907ce08fd8dc00b6ull},
    {ArmsA,23934,0,7,0x0c233d5f502d52d7ull,0x92f05dc79f6d5e24ull},
    {ArmsA,23934,0,0,0xc2504007d3434765ull,0x907ce08fd8dc00b6ull},
    {ArmsB,20904,23934,7,0x0c233d5f502d52d7ull,0x92f05dc79f6d5e24ull},
    {ArmsB,20904,23934,0,0xc2504007d3434765ull,0x907ce08fd8dc00b6ull},
    {Attachment,576,14007,1,0x29069da980f79326ull,0xb1ed45bc222523a0ull},
    {Attachment,576,14007,1,0x9a756d14d0c21f55ull,0xcdc5c1dbdb2e7948ull},
    {Attachment,144,14583,1,0x9f3fd6826b6a5437ull,0x140ba2b5a9df0d55ull},
    {Shared,2376,0,1,0x4e75eda8a532e74aull,0x584b2658e9a9d218ull},
    {Shared,432,0,1,0x6ad12c5476318ac6ull,0xc49825a98b4cc120ull},
    {AdsA,38589,0,7,0x53eed39c1f898c31ull,0x8ad0bd1936565978ull},
    {AdsA,38589,0,0,0x454609b9ef9ba34dull,0xb0aab8ba53ae2034ull},
    {AdsB,19965,24147,7,0x2525e826080a3affull,0xab8d993932638480ull},
    {AdsB,19965,24147,0,0x12d444eb76ccab68ull,0xd71895b6b3c04ecfull},
};
inline constexpr const char* keys[Count]={"Stalker2DrawWeapon","Stalker2DrawArmsA","Stalker2DrawArmsB",
    "Stalker2DrawAttachment","Stalker2DrawShared","Stalker2DrawAdsA","Stalker2DrawAdsB"};
inline constexpr const char* labels[Count]={"Weapon (14007 / 5136)","Arms A (23934)","Arms B (20904)",
    "Attachments (576 / 144)","Shared (2376 / 432)","ADS A (38589)","ADS B (19965)"};
inline std::atomic<unsigned> modes{0};
inline std::atomic<unsigned> hits[Count]{}, failures[Count]{};
inline unsigned pack(const int (&settings)[Count]) {
    unsigned result=0;
    for (unsigned i=0;i<Count;++i)
        if (settings[i]==Highlight || settings[i]==Hide) result|=unsigned(settings[i])<<(2*i);
    return result;
}
inline Group match(uint64_t vs,uint64_t ps,unsigned n,unsigned first,unsigned instances,unsigned targets) {
    if (instances==1)
        for (const auto& r:rules)
            if (n==r.indices && first==r.first && targets==r.targets && vs==r.vs && ps==r.ps)
                return r.group;
    return Count;
}
inline bool color_pair(uint64_t vs,uint64_t ps) {
    for (const auto& r:rules)
        if (r.targets && vs==r.vs && ps==r.ps) return true;
    return false;
}
}
