#pragma once
#include "cp_holo.h"
#include <vector>
#include <cstring>

// Each recording writes its private R8 target. A GPU fence on the producing
// queue protects reads. The existing presentation slot lease protects reuse.
namespace r2w::silhouette {
using Microsoft::WRL::ComPtr;
#include "timer.inc"
#include "direct.inc"
struct Snapshot {ComPtr<ID3D12Resource> image;Timer timer;};
inline std::shared_ptr<Snapshot> snapshots[7];
inline std::atomic<unsigned> expected{1},unsupported{0},copies{0},busy{0};
struct Layer {
    std::shared_ptr<Direct> direct;
    bool recordedDirect=false;
    std::shared_ptr<Snapshot> raw;
    unsigned draws=0,snapshotDraw=0;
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
inline std::atomic<unsigned> pendingCount{0};
// ReShade's execute event precedes the native submission. It can only arm
// a recording. Signal *after* ExecuteCommandLists returns on the producer.
inline bool arm(uint64_t list,ID3D12CommandQueue* producer){
    bool found=false;
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool)if(p && !p->queue && p->list==list){
        if(p->draws)expected=p->draws;
        if(p->raw)p->raw->timer.clockRate(producer);
        if(p->recordedDirect)p->direct->timer.clockRate(producer);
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
    for(auto& slot:snapshots)slot.reset();
    pendingCount=0;directRoot.Reset();directPSO.Reset();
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
        p->raw.reset();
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
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,&cv,IID_PPV_ARGS(p->image.GetAddressOf()))))return {};
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.NumDescriptors=1;hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(p->heap.GetAddressOf()))))return {};
        dev->CreateRenderTargetView(p->image.Get(),nullptr,p->heap->GetCPUDescriptorHandleForHeapStart());
        p->w=w;p->h=h;*best=p;
    }
    clear=true;(*best)->recordedDirect=false;
    auto& p=**best;p.draws=p.snapshotDraw=0;p.raw.reset();p.session=generation.load();p.list=list;p.queue=0;p.token=token;p.stamp=qpc_now();
    return *best;
}
inline void captureRaw(ID3D12GraphicsCommandList* list,ID3D12Device* dev,ID3D12Resource* src,Layer& a){
    auto d=src->GetDesc();
    if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.MipLevels!=1 ||
       d.DepthOrArraySize!=1 || d.SampleDesc.Count!=1 || d.Width<a.w || d.Height<a.h ||
       d.Width>8192 || d.Height>8192 || !(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) ||
       (d.Format!=DXGI_FORMAT_D32_FLOAT_S8X24_UINT && d.Format!=DXGI_FORMAT_R32G8X24_TYPELESS)){
        ++silhouette::unsupported;return;
    }
    // A small pool independent of the 32 light R8 masks. A layer retains its
    // snapshot until producer completion and all consumer leases have retired.
    {
        std::lock_guard<std::mutex> l(silhouette::lock);
        for(auto& slot:silhouette::snapshots){
            if(slot && slot.use_count()!=1)continue;
            if(!slot || slot->image->GetDesc().Width!=d.Width || slot->image->GetDesc().Height!=d.Height){
                D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;
                hp.CreationNodeMask=hp.VisibleNodeMask=1;
                d.Flags=D3D12_RESOURCE_FLAG_NONE;d.Format=DXGI_FORMAT_R32G8X24_TYPELESS;
                d.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;d.Alignment=0;
                auto tmp=std::make_shared<silhouette::Snapshot>();
                if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,
                    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(tmp->image.GetAddressOf())))){
                    ++silhouette::unsupported;return;
                }
                slot=tmp;
            }
            a.raw=slot;break;
        }
    }
    if(!a.raw){++silhouette::busy;return;}
    D3D12_RESOURCE_BARRIER b[2]{};
    for(auto& x:b)x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    // Only depth plane zero. Stencil is not touched.
    b[0].Transition={src,0,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_COPY_SOURCE};
    b[1].Transition={a.raw->image.Get(),0,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST};
    a.raw->timer.start(dev,list);
    list->ResourceBarrier(2,b);
    D3D12_TEXTURE_COPY_LOCATION from{},to{};
    from.pResource=src;to.pResource=a.raw->image.Get();
    from.Type=to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    for(auto& x:b)std::swap(x.Transition.StateBefore,x.Transition.StateAfter);
    list->ResourceBarrier(2,b);
    a.raw->timer.stop(list);
    a.snapshotDraw=a.draws;
    ++silhouette::copies;
}
inline unsigned pick(uint64_t queue,uint32_t token,Ref (&out)[7]){
    queueId=queue;
    std::lock_guard<std::mutex> l(lock);
    unsigned n=0;
    const auto now=qpc_now();
    const auto session=generation.load();
    // Only measure an exact, complete token. Never substitute an older pose.
    {
        bool usable=true;
        for(const auto& p:pool){
            if(!p || p->session!=session || p->token!=token ||
               qpc_ms(now-p->stamp)>150.)continue;
            if(!p->ready()){usable=false;++waiting;break;}
            if(n==7 || (n && (p->w!=out[0]->w || p->h!=out[0]->h))){
                usable=false;++overflow;break;
            }
            out[n++]=p;
        }
        if(!usable)while(n)out[--n].reset();
    }
    if(!n)++miss;
    else ++shown;
    return n;
}
}
