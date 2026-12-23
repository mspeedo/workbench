#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// PC x64. Camera signatures/layouts adapted from chasmlol (MIT,
// cp_engine.cpp). ink signatures from dariulone/cyberpunk-vr-port 6f55ff2
// (MIT notice in cp_marker.inc), widget layouts from RED4ext.SDK.
namespace r2w::cp_profile {
struct Site {
    const char* name;
    uint32_t rva;
    const char* prefix;
    size_t length;
    size_t gap=0;
    const char* suffix=nullptr;
    size_t tail=0;
    constexpr size_t width() const { return length+gap+tail; }
    bool matches(const uint8_t* p) const {
        return !std::memcmp(p,prefix,length) &&
               (!tail || !std::memcmp(p+length+gap,suffix,tail));
    }
};
template<size_t N,size_t M=1>
constexpr Site site(const char* name,uint32_t rva,const char (&bytes)[N],size_t gap=0,const char (&after)[M]=""){
    static_assert(N>1);
    return {name,rva,bytes,N-1,gap,after,M-1};
}
struct Matches {
    uint32_t first=0;
    unsigned count=0; // 2 = ambiguous
    void scan(const Site& s,const uint8_t* data,size_t n,uint32_t rva) {
        if(n<s.width() || count>=2)return;
        const auto end=data+n-s.width()+1;
        for(auto p=data;p<end && count<2;++p){
            p=static_cast<const uint8_t*>(std::memchr(p,static_cast<unsigned char>(s.prefix[0]),size_t(end-p)));
            if(!p)break;
            if(s.matches(p)){
                if(!count)first=rva+uint32_t(p-data);
                ++count;
            }
        }
    }
};

// Builds can share this ABI only after the field offsets and function
// prototypes have been checked. New layouts require their own definitions.
namespace abi251 {
constexpr double fixedScale=131072.0;
constexpr unsigned footPivot=48,vehiclePivot=0x30,armLength=0x4d4,poseInterface=0x120,poseRotation=16;
constexpr unsigned basisRight=0x280,basisUp=0x2a0,basisForward=0x290,basisEye=0x2b0;
constexpr unsigned actionsData=8,actionsCount=0x14,actionStride=0x30,actionValue=0xc;
constexpr unsigned lookYaw=2,lookPitch=1,frameEye=0x330,frameRotation=0x340;
constexpr unsigned planeStart=224,planeStride=992,planeRotation=0x10,planeFlags=921,weaponFirst=2,weaponLast=3;
constexpr unsigned getType=8,classParent=0x10,className=0x18,presentation=0x190,cacheRoot=0x170,widget=0x40,mappinWorldPos=0x138,clamped=0x158;
constexpr unsigned viewSystem=8,uiCamera=0x60,uiRotation=0x10,projection=0x190,canvasWidth=80,canvasHeight=84;
constexpr unsigned parent=0x168,proxy=0x148,proxyLayer=0x38,self=8,logic=0x128;
constexpr unsigned layerLock=0x198,entries=0x150,entryCount=0x15c,capacity=0x158,entryStride=0x130,entryController=0x108,plateWidget=0x198;
constexpr unsigned batchOwner=0x28,recordStride=0x130,vertexStride=24,textX=0x10,textY=0x14,projOwner=0xD0;
constexpr unsigned animRigArg=8,poseRemapArg=6,poseDescArg=7;
constexpr unsigned rigParents=0x40,rigBoneNames=0x50,rigBoneCount=0x58,rigRefMS=0x60,rigRefMSCount=0x68;
constexpr unsigned remapData=0x40,remapCounts=0x50,poseSlots=0x08,boneStride=48,boneRot=16;
    // Cyberpunk action name hashes: CameraMouseX, CameraMouseY, CameraX, CameraY.
    constexpr uint64_t kNames[4] = {
        0xCEA226A8E3DE8737ull,
        0xCEA225A8E3DE8584ull,
        0x88360689A2878182ull,
        0x88360789A2878335ull,
    };
} // namespace abi251
// Graphics-only matching stays independent of the executable fingerprint.
// 2.51 parallaxscreen_transparent_ui and _ui_txaa, then skinned
// parallaxscreen_transparent. Exclude static screens and glass_scope.
constexpr uint64_t sightPS=0x2bc195f5914f892bull, sightDiscardPS=0x03e43535a2ca72c0ull;
constexpr uint64_t glassPS=0x4e06662ffd634267ull, glassDiscardPS=0xfa8298f841c60fcbull;
constexpr uint64_t glassBonePS=0xa88f2632731fc3a9ull, glassBoneDiscardPS=0xa057acdaca3e1533ull;
struct Slot {uint32_t address,target;};
struct Profile {
    const char* version;
    uint32_t timestamp,imageSize;
    Site frame,look,planes,update,vehicle;
    Slot cameras[5]; // foot matrix, first person, on foot, driving, transition
    uint32_t viewTable,systemTable,animPose,projWorldPos;
    Site MappinUpdate,MappinPosition,Projection,Paint,Allocate,Quad,Triangles,Text;
};
inline constexpr Profile pc251{
    "2.51",0x6B0DCF48,0x06BBF000,
    site("set_frame_camera",0x3882E00,
         "\x40\x53\x48\x83\xEC\x40\x48\x8B\xD9\x48\x81\xC1\x30\x03\x00\x00\xE8",4,
         "\x48\x8B\x93\xB8\x06\x00\x00\x48\x85\xD2"),
    site("look_turn",0x25429C0,
         "\x4C\x89\x4C\x24\x20\x4C\x89\x44\x24\x18\x55\x56\x41\x54\x41\x55\x41\x56\x41\x57\x48\x8D\x6C\x24\x98\x48\x81\xEC\x68\x01\x00\x00\x44\x0F\x29\x9C\x24\x00\x01\x00\x00\x4C\x8B\xE2\x44\x0F\x29\xA4\x24\xF0\x00\x00\x00\x48\x8B\xF1\x44\x0F\x29\xAC\x24\xE0\x00\x00\x00\xE8"),
    site("plane_cameras",0x34642E0,
         "\x48\x8B\xC4\x48\x89\x50\x10\x48\x89\x48\x08\x55\x53\x56\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x8D\xA8\xF8\xF6\xFF\xFF\x48\x81\xEC\xC8\x09\x00\x00\x0F\x29\x70\xA8\x4D\x8D\xA0\xE0\x00\x00\x00"),
    site("camera_update",0x5E3A90,
         "\x4C\x8B\xDC\x49\x89\x5B\x10\x57\x48\x81\xEC\xF0\x00\x00\x00\x41\x0F\x29\x73\xE8\x4C\x8D\x49\x40\x41\x0F\x29\x7B\xD8\x4C\x8D\x41\x44\x45\x0F\x29\x43\xC8\x49\x8D\x43\x08\x45\x0F\x29\x4B\xB8\x48"),
    site("vehicle_solve",0x265F770,
         "\x48\x8B\xC4\x48\x89\x58\x20\x55\x56\x57\x48\x8D\x68\xC8"),
    {
        {0x47971c0 + 0x370,0x2029650},
        {0x47ae358 + 0x20,0x187d290},
        {0x4797120 + 0x20,0x2026eb0},
        {0x482abc8 + 0x20,0x26577b0},
        {0x4829a70 + 0x20,0x26577b0},
    },
    0x46D82F8,0x47FCB18,0x38AC3B0,0x1A408A0,
    site("MappinUpdate",0x309E590,"\x40\x55\x57\x41\x57\x48\x8d\xac\x24\x60\xfe\xff\xff\x48\x81\xec"),
    site("MappinPosition",0x309CCB0,"\x48\x89\x5c\x24\x10\x56\x48\x83\xec\x60\x80\xb9\xe3\x00\x00\x00"),
    site("Projection",0x1A40A50,"\x48\x8b\xc4\x48\x89\x58\x10\x48\x89\x70\x18\x55\x57\x41\x56\x48"),
    site("Paint",0xB0A280,"\x40\x55\x53\x56\x41\x57\x48\x8d\x6c\x24\xa8\x48\x81\xec\x58\x01"),
    site("Allocate",0xA617C0,"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xec\x30\x48"),
    site("Quad",0xAF5F80,"\x48\x8b\xc4\x4c\x89\x40\x18\x55\x53\x56\x41\x56\x41\x57\x48\x8d"),
    site("Triangles",0xAF6A60,"\x48\x8b\xc4\x48\x89\x50\x10\x48\x89\x48\x08\x53\x55\x41\x55\x48"),
    site("Text",0x3929050,"\x48\x8b\xc4\x4c\x89\x40\x18\x48\x89\x50\x10\x48\x89\x48\x08\x55"),
};
constexpr const Profile* lookup(uint32_t timestamp,uint32_t imageSize){
    return timestamp==pc251.timestamp && imageSize==pc251.imageSize ? &pc251 : nullptr;
}
constexpr bool fits(uint32_t imageSize,uint32_t rva,size_t bytes){
    return rva<imageSize && bytes<=imageSize-rva;
}
} // namespace r2w::cp_profile
