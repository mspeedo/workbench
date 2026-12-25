#pragma once
#include "cp_holo.h"
#include "weapon_policy.h"

namespace r2w::weapon {
using Microsoft::WRL::ComPtr;
inline std::atomic<bool> enabled{false},frameGeneration{false};
inline std::mutex lock;
inline ComPtr<ID3D12RootSignature> weaponRoot;
inline ComPtr<ID3D12PipelineState> depthPSO;
struct Direct {
    ComPtr<ID3D12DescriptorHeap> heap,cpu;
    ComPtr<ID3D12Resource> output;

    bool init(ID3D12Device* dev){
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.NumDescriptors=8;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap))))return false;
        hd.NumDescriptors=1;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&cpu))))return false;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=8;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COMMON,
                                              nullptr,IID_PPV_ARGS(&output))))return false;
        const UINT stride=dev->GetDescriptorHandleIncrementSize(hd.Type);
        auto h=heap->GetCPUDescriptorHandleForHeapStart();
        D3D12_SHADER_RESOURCE_VIEW_DESC s{};
        s.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        s.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
        s.Format=DXGI_FORMAT_R32_FLOAT;
        for(int i=1;i<4;i++){h.ptr+=stride;dev->CreateShaderResourceView(nullptr,&s,h);}
        D3D12_UNORDERED_ACCESS_VIEW_DESC u{};
        u.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;u.Format=DXGI_FORMAT_R32_TYPELESS;
        u.Buffer.NumElements=2;u.Buffer.Flags=D3D12_BUFFER_UAV_FLAG_RAW;
        dev->CreateUnorderedAccessView(output.Get(),nullptr,&u,cpu->GetCPUDescriptorHandleForHeapStart());
        for(int i=0;i<4;i++){h.ptr+=stride;dev->CreateUnorderedAccessView(i?nullptr:output.Get(),nullptr,&u,h);}
        return true;
    }
    // Only at list close. No subsequent game commands can depend on weaponRoot bindings.
    void record(ID3D12Device* dev,ID3D12GraphicsCommandList* list,ID3D12Resource* src,
                UINT w,UINT h,ID3D12RootSignature* weaponRoot,ID3D12PipelineState* depthPSO){
        D3D12_SHADER_RESOURCE_VIEW_DESC s{};
        s.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        s.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
        s.Format=DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        dev->CreateShaderResourceView(src,&s,heap->GetCPUDescriptorHandleForHeapStart());
        auto srv=heap->GetGPUDescriptorHandleForHeapStart(),uav=srv;
        uav.ptr+=4*dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

        list->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={src,0,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
        list->ResourceBarrier(1,&b);
        list->SetDescriptorHeaps(1,heap.GetAddressOf());
        list->SetComputeRootSignature(weaponRoot);list->SetPipelineState(depthPSO);
        const UINT zero[4]={},dims[]={w,h};
        D3D12_RESOURCE_BARRIER out{};
        out.Transition={output.Get(),0,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
        list->ResourceBarrier(1,&out);
        list->ClearUnorderedAccessViewUint(uav,cpu->GetCPUDescriptorHandleForHeapStart(),output.Get(),zero,0,nullptr);
        D3D12_RESOURCE_BARRIER sync{};sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;sync.UAV.pResource=output.Get();
        list->ResourceBarrier(1,&sync);
        list->SetComputeRoot32BitConstants(0,2,dims,0);
        list->SetComputeRootDescriptorTable(1,srv);list->SetComputeRootDescriptorTable(2,uav);
        list->Dispatch((w+15)/16,(h+15)/16,1);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        b.Transition={output.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COMMON};
        list->ResourceBarrier(1,&b);
    }
};
struct Layer : Direct {
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12CommandQueue> pending;
    uint64_t list=0,queue=0,value=0;
    unsigned session=0;
    bool ready()const{
        if(!queue || pending || !value)return false;
        const auto done=fence->GetCompletedValue();
        return done!=UINT64_MAX && done>=value;
    }
    uint32_t token=0;
    int64_t stamp=0;
    bool gun=false;
};
using Ref=std::shared_ptr<Layer>;

inline Ref pool[16];
inline std::atomic<unsigned> generation{1},signals{0},lateSignals{0},errors{0};
inline std::atomic<unsigned> pendingCount{0},recordingsOpen{0};
// ReShade's execute event precedes the native submission. It can only arm
// a recording. Signal *after* ExecuteCommandLists returns on the producer.
inline bool arm(uint64_t list,ID3D12CommandQueue* producer){
    bool found=false;
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool)if(p && !p->queue && p->list==list){
        p->pending=producer;p->queue=reinterpret_cast<uint64_t>(producer);
        --recordingsOpen;++pendingCount;found=true;
    }
    return found;
}
inline void complete(ID3D12CommandQueue* producer,UINT n,ID3D12CommandList* const* batch,bool reset=false){
    if(!pendingCount.load())return;
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool){
        if(!p || !p->pending || (producer && p->pending.Get()!=producer))continue;
        for(UINT i=0;i<n;++i){
            if(p->list!=reinterpret_cast<uint64_t>(batch[i]))continue;
            const auto next=p->value+1;
            const HRESULT hr=p->pending->Signal(p->fence.Get(),next);
            if(FAILED(hr)){++errors;break;}
            p->value=next;p->pending.Reset();--pendingCount;
            ++signals;if(reset)++lateSignals;
            break;
        }
    }
}
inline void resetList(uint64_t id){
    auto* list=reinterpret_cast<ID3D12CommandList*>(id);
    // A reset following execution also proves the submission has returned.
    complete(nullptr,1,&list,true);
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool)if(p && p->list==id && !p->queue){--recordingsOpen;p.reset();}
}
inline void release(){
    enabled=false;
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool){
        if(!p)continue;
        // Only teardown may drain. Never wait during presentation.
        if(p->pending){
            if(SUCCEEDED(p->pending->Signal(p->fence.Get(),p->value+1)))++p->value;
            p->pending.Reset();
        }
        if(p->value && p->fence->GetCompletedValue()<p->value)
            p->fence->SetEventOnCompletion(p->value,nullptr);
        p.reset();
    }
    recordingsOpen=0;pendingCount=0;weaponRoot.Reset();depthPSO.Reset();++generation;
}
// Each producer owns a heap and an eight-byte output until its fence passes
// and every consuming presentation slot has retired. Never wait for a slot.
inline void record(ID3D12Device* dev,ID3D12GraphicsCommandList* cmd,ID3D12Resource* src,
                   uint32_t token,unsigned w,unsigned h,bool gun,unsigned session){
    std::lock_guard<std::mutex> l(lock);
    if(!depthPSO || !weaponRoot || session!=generation.load() || !enabled.load())return;
    Ref* best=nullptr;
    for(auto& p:pool){
        if(!p){if(!best)best=&p;continue;}
        // The game can record several real frames ahead of presentation.
        // Completion of the producer alone does not mean a token was consumed.
        if(p->session==session && ms_since(p->stamp)<150.){
            if(p->token==token)return;
            if(int32_t(token-p->token)<4)continue;
        }
        if(p.use_count()!=1 || !p->ready())continue;
        if(!best || (*best && p->stamp<(*best)->stamp))best=&p;
    }
    if(!best)return;
    if(!*best){
        auto tmp=std::make_shared<Layer>();
        if(!tmp->init(dev) || FAILED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&tmp->fence))))return;
        *best=tmp;
    }
    auto& p=**best;
    p.list=reinterpret_cast<uint64_t>(cmd);p.queue=0;p.token=token;
    p.stamp=qpc_now();p.session=session;p.gun=gun;
    p.record(dev,cmd,src,w,h,weaponRoot.Get(),depthPSO.Get());
    ++recordingsOpen;
}
inline Ref pick(uint32_t token,unsigned session){
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool)if(p && p->token==token && p->session==session &&
       ms_since(p->stamp)<150. && p->ready())return p;
    return {};
}
}
