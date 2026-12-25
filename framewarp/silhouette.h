#pragma once
#include "cp_holo.h"
#include <vector>

// Each recording writes its private R8 target. A GPU fence on the producing
// queue protects reads. The existing presentation slot lease protects reuse.
namespace r2w::silhouette {
using Microsoft::WRL::ComPtr;
struct Layer {
    ComPtr<ID3D12Resource> image;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12CommandQueue> pending;
    uint64_t list=0,queue=0,value=0;
    unsigned session=0;
    bool ready()const{
        if(!queue || pending || !value)return false;
        const auto done=fence->GetCompletedValue();
        return done!=UINT64_MAX && done>=value;
    }
    uint32_t token=0,w=0,h=0;
    int64_t stamp=0;
};
using Ref=std::shared_ptr<Layer>;
inline std::atomic<bool> enabled{false};
inline std::atomic<uint64_t> queueId{0};
inline std::atomic<unsigned> gun{0},hands{0},shown{0},miss{0},failed{0},overflow{0},unbound{0};
inline std::atomic<unsigned> candidates{0},noCamera{0},noPSO{0},submittedCount{0},otherQueue{0},badViewport{0};
inline std::mutex lock;
inline Ref pool[32];
inline std::atomic<unsigned> generation{1},signals{0},lateSignals{0},errors{0},recent{0},waiting{0};
inline std::atomic<bool> allowRecent{true};
inline std::atomic<unsigned> pendingCount{0};
// ReShade's execute event precedes the native submission. It can only arm
// a recording. Signal *after* ExecuteCommandLists returns on the producer.
inline bool arm(uint64_t list,ID3D12CommandQueue* producer){
    bool found=false;
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool)if(p && !p->queue && p->list==list){
        p->pending=producer;p->queue=reinterpret_cast<uint64_t>(producer);
        ++pendingCount;++submittedCount;found=true;
        if(p->queue!=queueId.load())++otherQueue;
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
    for(auto& p:pool)if(p && p->list==id && !p->queue)p.reset();
}
inline void release(){
    queueId=0;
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
    pendingCount=0;
}
inline Ref target(ID3D12Device* dev,uint64_t list,uint32_t token,unsigned w,unsigned h,bool& clear){
    std::lock_guard<std::mutex> l(lock);
    const auto queue=queueId.load();
    if(!queue)return {};
    Ref* best=nullptr;
    for(auto& p:pool){
        if(!p){if(!best)best=&p;continue;}
        if(!p->queue && p->list==list && p->token==token && p->w==w && p->h==h){
            clear=false;return p;
        }
        if(p.use_count()!=1 || !p->ready())continue;
        if(uint32_t(token-p->token)<4 && ms_since(p->stamp)<500.)continue;
        if(!best || !*best || p->stamp<(*best)->stamp)best=&p;
    }
    if(!best)return {};
    if(!*best || (*best)->w!=w || (*best)->h!=h){
        auto p=std::make_shared<Layer>();
        if(FAILED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(p->fence.GetAddressOf()))))return {};
        D3D12_HEAP_PROPERTIES props{};props.Type=D3D12_HEAP_TYPE_DEFAULT;
        props.CreationNodeMask=props.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;
        d.DepthOrArraySize=d.MipLevels=1;d.Format=DXGI_FORMAT_R8_UNORM;
        d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE cv{};cv.Format=d.Format;
        if(FAILED(dev->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&cv,IID_PPV_ARGS(p->image.GetAddressOf()))))return {};
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.NumDescriptors=1;hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(p->heap.GetAddressOf()))))return {};
        dev->CreateRenderTargetView(p->image.Get(),nullptr,p->heap->GetCPUDescriptorHandleForHeapStart());
        p->w=w;p->h=h;*best=p;
    }
    clear=true;
    auto& p=**best;p.session=generation.load();p.list=list;p.queue=0;p.token=token;p.stamp=qpc_now();
    return *best;
}
inline unsigned pick(uint64_t queue,uint32_t token,Ref (&out)[7]){
    queueId=queue;
    std::lock_guard<std::mutex> l(lock);
    unsigned n=0;
    const auto now=qpc_now();
    const auto session=generation.load();
    int64_t newest=0;
    uint32_t use=token;
    bool exact=false;
    for(const auto& p:pool){
        if(!p || p->session!=session || qpc_ms(now-p->stamp)>150.)continue;
        if(!p->ready()){if(p->token==token)++waiting;continue;}
        if(p->token==token){exact=true;use=token;break;}
        // Diagnosis only: a recently completed prior pose can be shown if
        // the exact one is unavailable. Never apply it to protection.
        if(allowRecent.load() && uint32_t(token-p->token)<=3 &&
           qpc_ms(now-p->stamp)<90. && p->stamp>newest){
            use=p->token;newest=p->stamp;
        }
    }
    if(exact || newest)for(const auto& p:pool){
        if(!p || p->session!=session || p->token!=use || !p->ready() || qpc_ms(now-p->stamp)>150.)continue;
        if(n==7){++overflow;break;}
        if(!n || (p->w==out[0]->w && p->h==out[0]->h))out[n++]=p;
    }
    if(!n)++miss;
    else if(exact)++shown;
    else ++recent;
    return n;
}
}
