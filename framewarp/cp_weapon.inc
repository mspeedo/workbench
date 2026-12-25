// Observe the two validated Cyberpunk depth-writing pipelines. Never replay
// draws or change game bindings while the application is recording draws.
#include "weapon_gpu.h"
#include <unordered_map>
namespace r2w::weapon {
using namespace reshade::api;
using U=uint64_t;
struct Key {
    uint64_t vs=0,ps=0;
    unsigned rt=0,color=0,ds=0,z=0;
};
inline unsigned part(const Key& k){
    if(k.rt!=4 || k.color!=24 || k.ds!=20 || k.z!=2)return 0;
    if(k.vs==0xaaba04aa1aae9c91ull && k.ps==0xb798da6666c9d233ull)return 1;
    if(k.vs==0xaa064e5f96fab182ull && k.ps==0x02695c288a4dfbb3ull)return 2;
    return 0;
}

struct State {
    unsigned mode=0,kind=0;
    int w=0,h=0,lo=-1,hi=-1;
    U dsv=0,source=0;
    unsigned width=0,height=0,token=0;
    bool gun=false,conflict=false;
};
static std::mutex dataLock;
static std::unordered_map<U,unsigned> metadata;
static std::atomic<unsigned> revision{1};
static bool installed=false;
// D3D12 serializes recording of an individual list. Use the same per-thread
// lookup cache as the sight pass and invalidate it on list destruction.

static std::mutex recordingLock;
static std::unordered_map<U,State> recordings;
static std::atomic<unsigned> lifetime{1};
static State& recording(command_list* cmd){
    struct Cache { U key=0;unsigned epoch=0;State* state=nullptr; };
    static thread_local Cache local[8];
    const U key=reinterpret_cast<U>(cmd);
    auto& hit=local[(key>>5)&7];
    const unsigned epoch=lifetime.load(std::memory_order_acquire);
    if(hit.key!=key || hit.epoch!=epoch){
        std::lock_guard<std::mutex> l(recordingLock);
        hit={key,epoch,&recordings[key]};
    }
    auto& r=*hit.state;
    const unsigned mode=generation.load(std::memory_order_relaxed);
    if(r.mode!=mode){r={};r.mode=mode;}
    return r;
}
static void forgetState(command_list* cmd){
    std::lock_guard<std::mutex> l(recordingLock);
    if(recordings.erase(reinterpret_cast<U>(cmd)))++lifetime;
}
static void init(device* dev,pipeline_layout,uint32_t count,const pipeline_subobject* sub,pipeline p){
    if(!p.handle || dev->get_api()!=device_api::d3d12)return;
    Key k;
    for(uint32_t i=0;i<count;++i){
        const auto& s=sub[i]; if(!s.data || !s.count)continue;
        using T=pipeline_subobject_type;
        if(s.type==T::vertex_shader || s.type==T::pixel_shader){
            const auto& sh=*static_cast<const shader_desc*>(s.data);
            (s.type==T::vertex_shader?k.vs:k.ps)=cp_sight::hash_bytes(sh.code,sh.code_size);
        }else if(s.type==T::render_target_formats){
            k.rt=s.count;k.color=unsigned(*static_cast<const format*>(s.data));
        }else if(s.type==T::depth_stencil_format)k.ds=unsigned(*static_cast<const format*>(s.data));
        else if(s.type==T::depth_stencil_state){
            const auto& z=*static_cast<const depth_stencil_desc*>(s.data);
            k.z=z.depth_enable?(z.depth_write_mask?2u:1u):0u;
        }
    }

    if(auto kind=part(k)){
        std::lock_guard<std::mutex> l(dataLock);
        metadata[p.handle]=kind;++revision;
    }
}
static void destroy(device*,pipeline p){
    std::lock_guard<std::mutex> l(dataLock);
    if(metadata.erase(p.handle))++revision;
}
static bool active(){return enabled.load(std::memory_order_relaxed) && !t_own_commands;}
static void bind(command_list* cmd,pipeline_stage stage,pipeline p){
    if(!active() || !(unsigned(stage)&unsigned(pipeline_stage::vertex_shader|pipeline_stage::pixel_shader)))return;
    struct Entry {U key;unsigned rev,kind;};
    static thread_local Entry cache[256]{};
    auto& hit=cache[(p.handle>>5)&255];
    const unsigned rev=revision.load(std::memory_order_acquire);
    if(hit.rev!=rev || hit.key!=p.handle){
        std::lock_guard<std::mutex> l(dataLock);
        auto it=metadata.find(p.handle);
        hit={p.handle,rev,it==metadata.end()?0u:it->second};
    }
    recording(cmd).kind=hit.kind;
}
static void viewportChange(command_list* cmd,uint32_t first,uint32_t n,const viewport* vp){
    if(!active() || first)return;
    auto& s=recording(cmd);
    s.w=s.h=0;s.lo=s.hi=-1;
    if(n==1 && vp && vp->x==0 && vp->y==0 && vp->width>0 && vp->height>0 && vp->width<=65536 && vp->height<=65536 &&
       vp->min_depth>=0 && vp->min_depth<=1 && vp->max_depth>=0 && vp->max_depth<=1){
        s.w=int(vp->width+.5f);s.h=int(vp->height+.5f);
        s.lo=int(vp->min_depth*1000000+.5);s.hi=int(vp->max_depth*1000000+.5);
    }
}

static void targets(command_list* cmd,uint32_t n,const resource_view* rt,resource_view ds){
    if(active())recording(cmd).dsv=n==4 && rt?ds.handle:0;
}
static bool beginPass(command_list* cmd,uint32_t,const render_pass_render_target_desc*,
                      const render_pass_depth_stencil_desc*,render_pass_flags){
    if(active())recording(cmd).dsv=0;
    return false;
}
static bool endPass(command_list* cmd){if(active())recording(cmd).dsv=0;return false;}
static bool indexedDraw(command_list* cmd,unsigned n,unsigned instances,unsigned,int32_t,unsigned){
    if(!active() || !n || !instances)return false;
    auto& s=recording(cmd);
    if(!s.kind || !s.dsv || s.lo!=900000 || s.hi!=1000000 || !s.w || !s.h || s.conflict)return false;
    uint32_t token;
    if(!camera::cp_frame(token))return false;
    resource_view view{};view.handle=s.dsv;
    const auto src=cmd->get_device()->get_resource_from_view(view).handle;
    if(!src || (s.source && (src!=s.source || s.token!=token || s.width!=unsigned(s.w) || s.height!=unsigned(s.h)))){
        s.conflict=true;return false;
    }
    s.source=src;s.width=s.w;s.height=s.h;s.token=token;s.gun|=s.kind==1;
    return false;
}
static void observeDepth(command_list* cmd,uint32_t count,const resource* objects,
                         const resource_usage*,const resource_usage*){
    if(!active())return;
    auto& s=recording(cmd);
    if(!s.source)return;
    for(uint32_t i=0;i<count;++i)if(!objects || objects[i].handle==s.source){s.source=0;break;}
}
static void finishDepth(command_list* cmd){
    if(!active())return;
    auto& s=recording(cmd);
    if(!s.source || s.conflict)return;
    auto* list=reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
    auto* dev=reinterpret_cast<ID3D12Device*>(cmd->get_device()->get_native());
    auto* src=reinterpret_cast<ID3D12Resource*>(s.source);
    s.source=0;
    if(!list || !dev || list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT)return;
    const auto d=src->GetDesc();
    if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.MipLevels!=1 || d.DepthOrArraySize!=1 ||
       d.SampleDesc.Count!=1 || d.Width<s.width || d.Height<s.height || (d.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
       !(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) || d.Format!=DXGI_FORMAT_R32G8X24_TYPELESS)return;
    record(dev,list,src,s.token,s.width,s.height,s.gun,s.mode);
}
static void reset(command_list* cmd){
    if(recordingsOpen.load() || pendingCount.load())resetList(cmd->get_native());
    if(active())recording(cmd)={};
}
static void destroyList(command_list* cmd){resetList(cmd->get_native());forgetState(cmd);}
using SubmitFn=void (STDMETHODCALLTYPE*)(ID3D12CommandQueue*,UINT,ID3D12CommandList* const*);
static SubmitFn submitOriginal=nullptr;
static void STDMETHODCALLTYPE afterBatch(ID3D12CommandQueue* queue,UINT n,ID3D12CommandList* const* batch){
    submitOriginal(queue,n,batch);
    if(pendingCount.load())complete(queue,n,batch);
}
static void execute(command_queue* q,command_list* cmd){
    if(!recordingsOpen.load())return;
    auto* native=reinterpret_cast<ID3D12CommandQueue*>(q->get_native());
    if(!native || !arm(cmd->get_native(),native))return;
    // Install once, only when the weapon pass actually records its first layer.
    // ID3D12CommandQueue slot 10 is ExecuteCommandLists. Other implementations
    // can still publish completed layers via command-list reset.
    static std::once_flag once;
    std::call_once(once,[native]{
        void* entry=(*reinterpret_cast<void***>(native))[10];
        const bool ok=hooks::hook_function(entry,reinterpret_cast<void*>(&afterBatch),
            reinterpret_cast<void**>(&submitOriginal),"Weapon depth post-submit");
        logf(Log::info,"Weapon protection completion path: %s",ok?"producer fence":"reset fence only");
    });
}

static void tick(bool focus){
    if(!installed)return;
    const bool on=focus && frameGeneration.load() && g_settings.enabled && g_settings.cp_hud && g_settings.cp_weapon_depth &&
        g_settings.use_depth && !g_settings.weapon_mask && g_settings.near_exclude>0 &&
        !g_settings.present_mode && !cp_engine::is_driving() && !cp_engine::is_camera_animated();
    if(enabled.exchange(on) && !on)++generation;
}
static void events(bool add){
    if(add)installed=cp_engine::is_cyberpunk();
    if(!installed)return;
    if(!add)tick(false);
#define WP_EVENT(ev,fn) if(add)reshade::register_event<reshade::addon_event::ev>(fn);else reshade::unregister_event<reshade::addon_event::ev>(fn)
    WP_EVENT(bind_render_targets_and_depth_stencil,targets);
    WP_EVENT(begin_render_pass,beginPass);
    WP_EVENT(end_render_pass,endPass);
    WP_EVENT(execute_command_list,execute);
    WP_EVENT(init_pipeline,init);
    WP_EVENT(destroy_pipeline,destroy);
    WP_EVENT(bind_pipeline,bind);
    WP_EVENT(bind_viewports,viewportChange);
    WP_EVENT(reset_command_list,reset);
    WP_EVENT(barrier,observeDepth);
    WP_EVENT(close_command_list,finishDepth);
    WP_EVENT(destroy_command_list,destroyList);
    WP_EVENT(draw_indexed,indexedDraw);
#undef WP_EVENT
}


}
