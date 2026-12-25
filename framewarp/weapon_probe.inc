// Depth-tested gun and hand capture for Cyberpunk 2077.
#include "silhouette.h"
#include "gun_depth.h"
#include "probe_pso.h"
#include "weapon_probe.h"
#include <unordered_map>
#include <vector>
#include <cstring>

namespace r2w::weapon_probe {
using namespace reshade::api;
using U=uint64_t;
struct State {
    U depthSource=0,firstSource=0;
    std::weak_ptr<silhouette::Layer> directLayer;
    bool conflict=false;
    unsigned mode=0; U original=0; D3D12_CPU_DESCRIPTOR_HANDLE colors[4]{},dsv{}; Key pipelineKey; int w=0,h=0,lo=-1,hi=-1;};
static std::mutex dataLock;
static std::unordered_map<U,Key> metadata;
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
    const unsigned mode=silhouette::generation.load(std::memory_order_relaxed);
    if(r.mode!=mode){r={};r.mode=mode;}
    return r;
}
static void forgetState(command_list* cmd){
    std::lock_guard<std::mutex> l(recordingLock);
    if(recordings.erase(reinterpret_cast<U>(cmd)))++lifetime;
}
#include "silhouette.inc"
static void init(device* dev,pipeline_layout layout,uint32_t count,const pipeline_subobject* sub,pipeline p){
    if(cloning || !p.handle || dev->get_api()!=device_api::d3d12)return;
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
    if(!part(k))return;
    silhouette::ComPtr<ID3D12PipelineState> clone;
    if(const unsigned kind=part(k)){
        clone=makeMask(dev,layout,count,sub,kind);
        if(!clone)++silhouette::failed;
        logf(Log::info,"WeaponProbe %s mask pipeline %s",kind==1?"gun":"hand",clone?"ready":"failed");
    }
    std::lock_guard<std::mutex> l(dataLock);
    metadata[p.handle]=k;
    if(clone)clones.emplace(p.handle,std::move(clone));
}
static void destroy(device*,pipeline p){
    silhouette::ComPtr<ID3D12PipelineState> old;
    std::lock_guard<std::mutex> l(dataLock); metadata.erase(p.handle);
    auto it=clones.find(p.handle);
    if(it!=clones.end()){old=std::move(it->second);clones.erase(it);}
}
static bool active(){return silhouette::enabled.load(std::memory_order_relaxed) && silhouette::queueId.load(std::memory_order_relaxed) && !t_own_commands;}
static void bind(command_list* cmd,pipeline_stage stage,pipeline p){
    if(!active() || !(unsigned(stage)&unsigned(pipeline_stage::vertex_shader|pipeline_stage::pixel_shader)))return;
    auto& s=recording(cmd);
    std::lock_guard<std::mutex> l(dataLock);
    auto it=metadata.find(p.handle);
    s.original=p.handle;
    s.pipelineKey=it==metadata.end()?Key{}:it->second;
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
static void reset(command_list* cmd){
    if(silhouette::queueId.load() || silhouette::pendingCount.load())silhouette::resetList(cmd->get_native());
    if(active())recording(cmd)={};
}
static void destroyList(command_list* cmd){
    silhouette::resetList(cmd->get_native());
    forgetState(cmd);
}
static bool indexedDraw(command_list* cmd,unsigned n,unsigned instances,unsigned first,int32_t offset,uint32_t startInstance){
    if(!active() || !n || !instances)return false;
    const auto& s=recording(cmd);
    if(!s.pipelineKey.vs)return false;
    Key k=s.pipelineKey;
    k.w=s.w;k.h=s.h;k.lo=s.lo;k.hi=s.hi;
    k.indexed=1;k.n=n;k.instances=instances;k.first=first;
    if(!plane(k))return false;
    silhouette::ComPtr<ID3D12PipelineState> clone;
    {
        std::lock_guard<std::mutex> l(dataLock);
        auto it=clones.find(s.original);
        if(it==clones.end())return false;
        clone=it->second;
    }
    const State saved=s;
    return replay(cmd,saved,k,clone.Get(),offset,startInstance);
}
static void tick(bool focus){
    if(!installed)return;
    const bool on=gun_depth::running.load() && focus && g_settings.enabled && g_settings.cp_hud &&
        !g_settings.present_mode && !cp_engine::is_driving() && !cp_engine::is_camera_animated();
    if(silhouette::enabled.exchange(on) && !on){
        ++silhouette::generation;
        silhouette::queueId=0;
    }
}
#include "direct_hooks.inc"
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
