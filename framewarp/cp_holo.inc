#include "cp_holo.h"
#include "cp_optic.h"
#include <unordered_map>

namespace r2w::cp_sight {
using namespace reshade::api;
using U=uint64_t;
static bool installed=false;

static std::mutex meta_lock;
struct PipelineInfo { U hash; Optic optic; bool additive; };
static FWAdapter rules{};
// Evidence since the last rule change. A missing match is inconclusive while
// the game is still loading pipelines or the player hasn't used a sight yet.
static std::atomic<bool> seen_candidate{false};
static uint64_t rule_generation=0;
static std::atomic<bool> allow_scaled{true};
static_assert(unsigned(Optic::None)==6);

static std::unordered_map<U,PipelineInfo> pipes;
// Cheap negative lookup. Bits are never cleared on destroy so collisions or
// handle reuse can only cause a metadata check, never a false shader match.
static std::atomic<U> candidateBits[256]{};
static unsigned bucket(U handle){return unsigned((handle*0x9e3779b97f4a7c15ull)>>50);}

static U hash_bytes(const void* ptr,size_t n) {
    if (!ptr || !n) return 0;
    auto p=static_cast<const unsigned char*>(ptr);
    U h=14695981039346656037ull;
    for(size_t i=0;i<n;++i) h=(h^p[i])*1099511628211ull;
    return h;
}
static void init(device* dev,pipeline_layout,uint32_t count,const pipeline_subobject* sub,pipeline pipe) {
    if (!pipe.handle || dev->get_api()!=device_api::d3d12) return;
    if(!installed)return;
    const blend_desc* blend=nullptr;
    U ps=0;
    for(uint32_t i=0;i<count;++i){
        const auto& s=sub[i];
        if(!s.data || !s.count)continue;
        const auto* sh=static_cast<const shader_desc*>(s.data);
        if(s.type==pipeline_subobject_type::pixel_shader)ps=hash_bytes(sh->code,sh->code_size);
        if(s.type==pipeline_subobject_type::blend_state)blend=static_cast<const blend_desc*>(s.data);
    }
    if (!ps) return;
    const bool additive=blend && blend->blend_enable[0] &&
        blend->color_blend_op[0]==blend_op::add && blend->dest_color_blend_factor[0]==blend_factor::one;
    std::lock_guard<std::mutex> l(meta_lock);
    const auto optic=Optic(fw_rules::optic(rules,ps));
    pipes[pipe.handle]={ps,optic,additive};
    if(optic==Optic::None)return;
    seen_candidate.store(true,std::memory_order_relaxed);
    const auto b=bucket(pipe.handle);
    candidateBits[b>>6].fetch_or(U(1)<<(b&63));
}
static void destroy(device*,pipeline p){
    if(!installed)return;
    std::lock_guard<std::mutex> l(meta_lock);
    pipes.erase(p.handle);
}
struct Attachments {
    D3D12_CPU_DESCRIPTOR_HANDLE colors[8]{},depth{};
    unsigned count=0,samples=0;
};
static bool redirect(reshade::api::command_list* cmd,const Group& group,const Attachments& saved,
                     unsigned n,unsigned instances,unsigned first,int base,unsigned firstInstance, unsigned plane,uint32_t token,bool additive){
    if(!cp_holo::live() || !g_settings.cp_hud || !g_settings.enabled || g_settings.present_mode)
        return false;

    if(group.optic==Optic::LineDiscard && !allow_scaled.load(std::memory_order_relaxed) &&
       ((U(group.w)<<32)|group.h)!=cp_holo::outputSize.load())return false;
    if(!saved.count || !shaderTarget(group,saved.samples,cp_holo::outputSize.load()))return false;
    for(unsigned i=0;i<saved.count;++i) if(!saved.colors[i].ptr)return false;
    auto* dev=reinterpret_cast<ID3D12Device*>(cmd->get_device()->get_native());
    auto* list=reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
    if(!dev || !list || list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT)return false;
    auto layer=cp_holo::appendLayer(plane,token,cmd->get_native(),group.w,group.h,additive);
    const bool append=bool(layer);
    if(!layer)layer=cp_holo::reserve(dev,plane,token,group.w,group.h,cmd->get_native(),additive);
    if(!layer)return false;
    auto out=saved;
    out.colors[0]=layer->heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_RESOURCE_BARRIER b{};
    b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource=layer->texture.Get();
    b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore=D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    b.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
    const float clear[4]={};
    // Native list avoids reentering the ReShade event. Preserve PSO, constants, DSV
    // and auxiliary attachments. Exactly one draw runs, with only RTV0 changed.
    list->ResourceBarrier(1,&b);
    if(!append)list->ClearRenderTargetView(out.colors[0],clear,0,nullptr);
    list->OMSetRenderTargets(out.count,out.colors,FALSE,out.depth.ptr?&out.depth:nullptr);
    if(group.kind==Draw)list->DrawInstanced(n,instances,first,firstInstance);
    else list->DrawIndexedInstanced(n,instances,first,base,firstInstance);
    list->OMSetRenderTargets(saved.count,saved.colors,FALSE,saved.depth.ptr?&saved.depth:nullptr);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    list->ResourceBarrier(1,&b);
    return true;
}
// D3D12 serializes recording per command list, not across lists. Keep hot
// state on the recording without a shared lock per draw.
// References into unordered_map survive rehash. Destroy invalidates TLS caches.
struct Recording {
    Optic optic=Optic::None;
    bool additive=false;
    Attachments targets{};
    resource_view view{};
    unsigned mode=0;
};
static std::mutex recordingLock;
static std::unordered_map<Id,Recording> recordings;
static std::atomic<unsigned> lifetime{1},modeEpoch{1};
static Recording& recording(command_list* cmd){
    struct Cache { Id key=0;unsigned epoch=0;Recording* state=nullptr; };
    static thread_local Cache local[8];
    const Id key=reinterpret_cast<Id>(cmd);
    auto& hit=local[(key>>5)&7];
    const unsigned epoch=lifetime.load(std::memory_order_acquire);
    if(hit.key!=key || hit.epoch!=epoch){
        std::lock_guard<std::mutex> l(recordingLock);
        hit={key,epoch,&recordings[key]};
    }
    auto& r=*hit.state;
    const unsigned mode=modeEpoch.load(std::memory_order_relaxed);
    if(r.mode!=mode){r={};r.mode=mode;}
    return r;
}
static void forgetRecording(command_list* cmd){
    std::lock_guard<std::mutex> l(recordingLock);
    if(recordings.erase(reinterpret_cast<Id>(cmd)))++lifetime;
}
static bool indexedWork(command_list* cmd,unsigned n,unsigned instances,unsigned first,int base,unsigned firstInstance,Kind kind=Indexed){
    if(t_own_commands)return false;
    if(!cp_holo::enabled.load(std::memory_order_relaxed))return false;
    const auto& r=recording(cmd);
    if(r.optic==Optic::None || !r.targets.count || !cp_holo::live())return false;
    uint32_t token=0;
    if(!camera::cp_frame(token))return false;
    Group g{};
    g.optic=r.optic;g.kind=kind;
    Attachments saved=r.targets;
    auto* device=cmd->get_device();
    auto target=device->get_resource_from_view(r.view);
    if(!target.handle)return false;
    const auto desc=device->get_resource_desc(target);
    g.w=desc.texture.width;g.h=desc.texture.height;g.format=unsigned(desc.texture.format);
    saved.samples=desc.texture.samples;
    return redirect(cmd,g,saved,n,instances,first,base,firstInstance,shaderPlane(r.optic),token,r.additive);
}

static bool active(){return cp_holo::enabled.load(std::memory_order_relaxed) && !t_own_commands;}
static void bind(command_list* cmd,pipeline_stage stage,pipeline p){
    if(!(unsigned(stage)&0x100088) || !active())return;
    auto& r=recording(cmd);
    r.optic=Optic::None;
    const auto b=bucket(p.handle);
    if(!(candidateBits[b>>6].load()&(U(1)<<(b&63))))return;
    std::lock_guard<std::mutex> l(meta_lock);
    auto it=pipes.find(p.handle);
    if(it!=pipes.end()){r.optic=it->second.optic;r.additive=it->second.additive;}
}
static void targets(command_list* cmd,uint32_t n,const resource_view* rt,resource_view ds){
    if(!active())return;
    auto& r=recording(cmd);
    r.targets.count=0;
    if(!rt || !n || n>8 || !rt[0].handle)return;
    r.view=rt[0];r.targets.count=n;r.targets.depth.ptr=ds.handle;
    for(unsigned i=0;i<n;++i)r.targets.colors[i].ptr=rt[i].handle;
}
static bool begin_pass(command_list* cmd,uint32_t,const render_pass_render_target_desc*,
                       const render_pass_depth_stencil_desc*,render_pass_flags){
    if(active())recording(cmd).targets.count=0;
    return false;
}
static bool end_pass(command_list* cmd){
    if(active())recording(cmd).targets.count=0;
    return false;
}
static void reset(command_list* cmd){if(active())recording(cmd)={};}
static void dispose(command_list* cmd){forgetRecording(cmd);}
static void submit(command_queue*,command_list* cmd){if(!t_own_commands && cp_holo::pending.load())cp_holo::submitted(cmd->get_native());}
static bool draw_call(command_list* cmd,uint32_t n,uint32_t instances,uint32_t start,uint32_t first){
    return indexedWork(cmd,n,instances,start,0,first,Draw);
}
static bool indexed(command_list* cmd,uint32_t n,uint32_t instances,uint32_t start,int32_t base,uint32_t first){
    return indexedWork(cmd,n,instances,start,base,first);
}
// ReShade dispatches a vector of callbacks on multiple recording threads.
// Change registration only at addon attach/detach. An off launch installs none.
static void events(bool add){
    if(add)installed=cp_engine::is_cyberpunk() && reticle_at_startup();
    if(!installed)return;
    if(!add)cp_holo::enabled=false;
#define CP_EVENT(event,fn) if(add) reshade::register_event<reshade::addon_event::event>(fn); else reshade::unregister_event<reshade::addon_event::event>(fn)
    CP_EVENT(init_pipeline,init);
    CP_EVENT(destroy_pipeline,destroy);
    CP_EVENT(bind_pipeline,bind);
    CP_EVENT(bind_render_targets_and_depth_stencil,targets);
    CP_EVENT(begin_render_pass,begin_pass);
    CP_EVENT(end_render_pass,end_pass);
    CP_EVENT(reset_command_list,reset);
    CP_EVENT(destroy_command_list,dispose);
    CP_EVENT(execute_command_list,submit);
    CP_EVENT(draw,draw_call);
    CP_EVENT(draw_indexed,indexed);
#undef CP_EVENT
}
static void tick(){
    if(!installed)return;
    fw_live::Lease api;
    if (rule_generation!=fw_live::engine_generation) {
        const auto next=fw_live::rules(api,FW_CYBERPUNK);
        std::lock_guard<std::mutex> guard(meta_lock);
        rule_generation=fw_live::engine_generation;
        if (std::memcmp(next.optics,rules.optics,sizeof(rules.optics)) || next.allow_scaled!=rules.allow_scaled) {
            rules=next;
            seen_candidate.store(false,std::memory_order_relaxed);
            allow_scaled.store(rules.allow_scaled!=0);
            for (auto& bits:candidateBits) bits.store(0);
            for (auto& entry:pipes) {
                entry.second.optic=Optic(fw_rules::optic(rules,entry.second.hash));
                if(entry.second.optic==Optic::None)continue;
                seen_candidate.store(true,std::memory_order_relaxed);
                const auto b=bucket(entry.first);
                candidateBits[b>>6].fetch_or(U(1)<<(b&63));
            }
            ++modeEpoch;
        }
    }
    const bool on=g_settings.cp_hud && g_settings.cp_reticle && g_settings.enabled && !g_settings.present_mode &&
        !g_scope_zoom_paused.load(std::memory_order_relaxed);
    if(cp_holo::enabled.load()!=on){
        cp_holo::heartbeat=0;
        ++modeEpoch;
        cp_holo::enabled=on;
    }
}
}
