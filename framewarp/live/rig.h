#pragma once
#include "abi.h"
namespace fw_engine {
inline FWRigRules rig_rules() {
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

    FWRigRules r{};
    const uint64_t bones[]={kBoneCamCtrl, kBoneCamAim, kBoneHead, kBoneRightHand, kBoneLeftHand, kBoneRightFore, kBoneLeftFore, kBoneWeaponR, kBoneWeaponL};
    for (unsigned i=0;i<9;++i) r.bones[i]=bones[i];
    for (unsigned i=0;i<sizeof(kWeaponMarkers)/sizeof(uint64_t);++i) r.markers[i]=kWeaponMarkers[i];
    return r;
}
}
