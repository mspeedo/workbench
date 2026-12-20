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
struct Readback { Buffer before,after;Optic optic{}; };
// Only the presentation thread owns profiles. A game recording thread can
// claim one crop when requested. A failed or stale request never hides a draw.
inline std::map<Optic,cp_fit::Profile> profiles;
inline std::atomic<bool> requested{false};
inline std::atomic<uint64_t> nativeToken{0};
inline void cancel(){requested=false;nativeToken=0;}
inline void crop(ID3D12GraphicsCommandList* list,ID3D12Resource* src,ID3D12Resource* dst,
                 unsigned w,unsigned h,D3D12_RESOURCE_STATES rest){
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource=src;b.Transition.Subresource=0;
    b.Transition.StateBefore=rest;b.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
    const UINT x=(w-cp_fit::W)/2,y=(h-cp_fit::H)/2;
    D3D12_BOX box{x,y,0,x+cp_fit::W,y+cp_fit::H,1};
    D3D12_TEXTURE_COPY_LOCATION from{},to{};
    from.pResource=src;from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource=dst;to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint.Footprint={DXGI_FORMAT_R16G16B16A16_FLOAT,cp_fit::W,cp_fit::H,1,cp_fit::W*8};
    list->ResourceBarrier(1,&b);
    list->CopyTextureRegion(&to,0,0,0,&from,&box);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    list->ResourceBarrier(1,&b);
}
inline bool probe(ID3D12Device* dev,ID3D12GraphicsCommandList* list,ID3D12Resource* scene,Buffer& out,unsigned w,unsigned h){
    if(!requested.load() || !requested.exchange(false) || !scene || w<cp_fit::W || h<cp_fit::H)return false;
    auto d=scene->GetDesc();
    if(d.Width!=w || d.Height!=h || d.DepthOrArraySize!=1 || d.MipLevels!=1 ||
       d.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT || d.SampleDesc.Count!=1)return false;
    if(!out){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=cp_fit::bytes;desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(FAILED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,
              nullptr,IID_PPV_ARGS(out.GetAddressOf()))))return false;
    }
    crop(list,scene,out.Get(),w,h,D3D12_RESOURCE_STATE_RENDER_TARGET);
    return true;
}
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
