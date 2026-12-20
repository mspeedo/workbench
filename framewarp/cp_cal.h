#pragma once
#include "cp_fit.h"
#include "common.h"
#include <atomic>
#include <map>
#include <d3d12.h>
#include <wrl/client.h>
namespace r2w::cp_cal {
using Signature=std::array<uint64_t,6>;
using Optic=std::array<Signature,2>;
constexpr uint64_t entireShader=~uint64_t(0);
inline bool sameLayer(const Signature& a,const Signature& b){
    return a==b || (a[3]==entireShader && b[3]==entireShader && a[0]==b[0]);
}
using Buffer=Microsoft::WRL::ComPtr<ID3D12Resource>;
inline std::atomic<uint64_t> nativeToken{0};
inline void cancel(){nativeToken=0;}
}
#include "cp_native.h"
namespace r2w::cp_cal {
// Low 32 bits identify exactly one game picture, upper bits mark observed planes.
inline bool nativeDraw(uint32_t token,unsigned plane){
    auto v=nativeToken.load();
    while(v && uint32_t(v)==token){
        if(nativeToken.compare_exchange_weak(v,v|(2ull<< (32+plane))))return true;
    }
    return false;
}
struct Match {
    cp_fit::Gains gains{},current{};
    bool valid=false;
    int64_t retry=0;
};
inline std::map<Optic,Match> matches;
struct Pair {
    Buffer pixels;
    Optic optic{};
    uint32_t token=0,w=0,h=0;
    float sx=1,sy=1,dx=0,dy=0;
    bool glass=false,clean=false,ready=false;
    int64_t started=0;
    cp_native::Measurement fit;
};
inline Pair pair;
}
