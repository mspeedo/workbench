// Diagnostic draw browser and optional depth-tested silhouette preview.
#include "silhouette.h"
#include "probe_pso.h"
#include "weapon_probe.h"
#include <map>
#include <vector>
#include <cstring>

namespace r2w::weapon_probe {
using namespace reshade::api;
using U=uint64_t;
struct State {U original=0; D3D12_CPU_DESCRIPTOR_HANDLE colors[4]{},dsv{}; Key pipelineKey; int w=0,h=0,lo=-1,hi=-1;};
using Counts=std::map<Key,unsigned>;
struct Scan {
    Counts keys;
    unsigned indirect=0,unknown=0,overflow=0,draws=0;
};
static std::mutex dataLock,uiLock;
static std::unordered_map<U,Key> metadata;
static std::unordered_map<command_list*,State> lists;
static bool installed=false;
enum Mode {Idle,Collect,Preview,Silhouette};
static std::atomic<int> mode{Idle};
static Scan working,base,armed;
static std::vector<Rule> live,pins;
static unsigned hits=0;
static const char* names[]={"Draw range","Count + instances","VS + PS","Vertex shader","Pixel shader"};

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
    if(!k.vs && !k.ps)return;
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
static bool active(){return mode.load(std::memory_order_relaxed)!=Idle && !t_own_commands;}
static void bind(command_list* cmd,pipeline_stage stage,pipeline p){
    if(!active() || !(unsigned(stage)&unsigned(pipeline_stage::vertex_shader|pipeline_stage::pixel_shader)))return;
    std::lock_guard<std::mutex> l(dataLock);
    auto it=metadata.find(p.handle);
    lists[cmd].original=p.handle;
    lists[cmd].pipelineKey=it==metadata.end()?Key{}:it->second;
}
static void viewportChange(command_list* cmd,uint32_t first,uint32_t n,const viewport* vp){
    if(!active() || first)return;
    std::lock_guard<std::mutex> l(dataLock);
    auto& s=lists[cmd];
    s.w=s.h=0;s.lo=s.hi=-1;
    if((mode!=Silhouette || (n==1 && vp && vp->x==0 && vp->y==0)) && n && vp && vp->width>0 && vp->height>0 && vp->width<=65536 && vp->height<=65536 &&
       vp->min_depth>=0 && vp->min_depth<=1 && vp->max_depth>=0 && vp->max_depth<=1){
        s.w=int(vp->width+.5f);s.h=int(vp->height+.5f);
        s.lo=int(vp->min_depth*1000000+.5);s.hi=int(vp->max_depth*1000000+.5);
    }
}
static void reset(command_list* cmd){
    if(silhouette::queueId.load())silhouette::resetList(cmd->get_native());
    if(mode.load()==Idle)return;
    std::lock_guard<std::mutex> l(dataLock);lists.erase(cmd);
}
static bool direct(command_list* cmd,unsigned indexed,unsigned n,unsigned instances,unsigned first,int32_t offset=0,uint32_t startInstance=0){
    if(!active() || !n || !instances)return false;
    std::unique_lock<std::mutex> l(dataLock);
    const int m=mode.load();
    if(m==Idle)return false;
    auto it=lists.find(cmd);
    if(it==lists.end() || (!it->second.pipelineKey.vs && !it->second.pipelineKey.ps)){
        if(m==Collect)++working.unknown;
        return false;
    }
    const auto& s=it->second;
    Key k=s.pipelineKey;
    k.w=s.w;k.h=s.h;k.lo=s.lo;k.hi=s.hi;
    k.indexed=indexed;k.n=n;k.instances=instances;k.first=first;
    if(m==Silhouette){
        if(!indexed || !part(k))return false;
        ++silhouette::candidates;
        if(!plane(k)){++silhouette::badViewport;return false;}
        if(!silhouette::queueId.load())return false;
        auto found=clones.find(s.original);
        if(found==clones.end()){++silhouette::noPSO;return false;}
        auto clone=found->second;
        State saved=s;
        l.unlock();
        return replay(cmd,saved,k,clone.Get(),offset,startInstance);
    }
    if(m==Collect){
        ++working.draws;
        if(working.keys.size()>=32768 && !working.keys.count(k)){++working.overflow;return false;}
        ++working.keys[k];
    }else{
        for(const auto& rule:live)if(rule.matches(k)){
            ++hits;return true;
        }
    }
    return false;
}
static bool draw(command_list* c,uint32_t n,uint32_t i,uint32_t first,uint32_t){return direct(c,0,n,i,first);}
static bool indexedDraw(command_list* c,uint32_t n,uint32_t i,uint32_t first,int32_t offset,uint32_t instance){return direct(c,1,n,i,first,offset,instance);}
static bool indirectCall(command_list*,indirect_command,resource,uint64_t,uint32_t,uint32_t){
    if(mode.load()==Collect && !t_own_commands){
        std::lock_guard<std::mutex> l(dataLock);if(mode.load()==Collect)++working.indirect;
    }
    return false;
}
static void events(bool add){
    if(add)installed=cp_engine::is_cyberpunk();
    if(!installed)return;
    if(!add)mode=Idle;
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
    WP_EVENT(destroy_command_list,reset);
    WP_EVENT(draw,draw);
    WP_EVENT(draw_indexed,indexedDraw);
    WP_EVENT(draw_or_dispatch_indirect,indirectCall);
#undef WP_EVENT
}

// UI/present thread only, serialized separately from graphics callbacks.
static std::vector<Key> rows;
static int pending=0,pos=0,scope=Range;
static bool onlyNew=false,depthOnly=false,ranged=false,meshOnly=true;
static int64_t startAt=0;
static bool shortcuts=false;
static char status[220]="Capture the same view with the gun holstered (A), then equipped (B).";
static void rebuild(){
    rows.clear();pos=0;
    for(const auto& pair:armed.keys){
        const auto& k=pair.first;
        if((onlyNew && base.keys.count(k)) || (depthOnly && !k.z && !k.ds) ||
           (ranged && !k.custom()) || (meshOnly && (!k.indexed || k.n<12)))continue;
        rows.push_back(k);
    }
    auto score=[](const Key& k){
        return (base.keys.count(k)?0:16)+(k.custom()?8:0)+((k.ds||k.z)?4:0)+
               (k.w>k.h && k.h>=480?2:0)+(k.instances==1?1:0);
    };
    std::stable_sort(rows.begin(),rows.end(),[&](const Key& a,const Key& b){return score(a)>score(b);});
}
static void stop(){
    std::lock_guard<std::mutex> l(dataLock);
    if(mode==Preview)std::snprintf(status,sizeof(status),"Restored. %u matching draw calls skipped.",hits);
    else if(pending)std::snprintf(status,sizeof(status),"Capture cancelled.");
    silhouette::enabled=false;
    pending=0;mode=Idle;lists.clear();live.clear();
}
static void start(int which){
    stop();pending=which;startAt=qpc_now()+3*qpc_freq();
}
static void report(const char* label,const Rule& rule){
    const auto& k=rule.k;
    logf(Log::info,"WeaponProbe %s %s VS=%016llx PS=%016llx RT=%u F=%u DS=%u Z=%u viewport=%dx%d [%d,%d] I=%u n=%u instances=%u first=%u",
         label,names[rule.scope],(unsigned long long)k.vs,(unsigned long long)k.ps,k.rt,k.color,k.ds,k.z,k.w,k.h,k.lo,k.hi,k.indexed,k.n,k.instances,k.first);
}
static void preview(bool combined){
    if(pending)return;
    if(combined?pins.empty():rows.empty())return;
    std::vector<Rule> rules=combined?pins:std::vector<Rule>{{rows[pos],scope}};
    for(const auto& rule:rules){
        if(!rule.matches(rule.k)){stop();std::snprintf(status,sizeof(status),"Selected shader missing. Choose another scope.");return;}
        if(combined)report("hide",rule);
    }
    std::lock_guard<std::mutex> l(dataLock);
    // Swap rules without an idle gap or dropping in-flight list bindings.
    silhouette::enabled=false;
    if(mode!=Preview)lists.clear();
    live=std::move(rules);hits=0;mode=Preview;
}
static void step(int dir){
    if(rows.empty())return;
    pos=(pos+dir+int(rows.size()))%int(rows.size());
    preview(false);
}
static const char* stage(unsigned built){
    using namespace silhouette;
    if(!built && failed.load())return "Mask creation failed. Check WeaponProbe V5 HRESULT in ReShade.log.";
    if(!built)return "Waiting for a known gun or hand shader.";
    if(!shown.load() && !recent.load() && !miss.load())return "Waiting for in-game Frame Warp + MFG blit.";
    if(!candidates.load())return "No matching draws yet. Equip a weapon in first person.";
    if(candidates.load()==badViewport.load())return "No matching first-person viewport.";
    if(!gun.load() && !hands.load()){
        if(noPSO.load())return "Draw found but its mask pipeline is unavailable.";
        if(unbound.load())return "Draw found without usable render targets or depth.";
        if(noCamera.load())return "Draw found without a recent camera token.";
        return "Waiting for mask recording.";
    }
    if(!submittedCount.load())return "Recorded masks waiting for command submission.";
    if(!signals.load())return "Waiting for producer fence signal.";
    if(!shown.load() && !recent.load())return "Waiting for completed mask or matching frame.";
    if(!shown.load())return "Showing recent completed masks only. May lag during movement.";
    return "Mask layers submitted to preview. Check colors on the gun and hands.";
}
static void tick(bool focus){
    if(!installed)return;
    std::lock_guard<std::mutex> u(uiLock);
    if(!focus){if(pending || mode!=Idle)stop();return;}
    if(pending && qpc_now()>=startAt){
        if(mode==Idle){
            std::lock_guard<std::mutex> l(dataLock);
            lists.clear();working={};mode=Collect;startAt=qpc_now()+qpc_freq()*3/4;
        }else{
            auto& dst=pending==1?base:armed;
            {
                std::lock_guard<std::mutex> l(dataLock);
                mode=Idle;lists.clear();dst=std::move(working);
            }
            std::snprintf(status,sizeof(status),"%c: %u direct, %u unique, %u indirect events, %u unknown, %u overflow.",
                pending==1?'A':'B',dst.draws,unsigned(dst.keys.size()),dst.indirect,dst.unknown,dst.overflow);
            pending=0;rebuild();
        }
    }
    if(mode==Silhouette){
        static int64_t last=0;
        if(ms_since(last)>2000.){
            last=qpc_now();
            unsigned built;
            {std::lock_guard<std::mutex> l(dataLock);built=unsigned(clones.size());}
            using namespace silhouette;
            logf(Log::info,"WeaponProbe V5 %s built=%u failed=%u draws=%u wrongVP=%u noPSO=%u unbound=%u noCamera=%u gun=%u hands=%u submitted=%u otherQueue=%u signals=%u resetSignals=%u signalErrors=%u pending=%u notReady=%u exact=%u recent=%u missing=%u overflow=%u",
                stage(built),built,failed.load(),candidates.load(),badViewport.load(),noPSO.load(),unbound.load(),noCamera.load(),gun.load(),hands.load(),submittedCount.load(),otherQueue.load(),signals.load(),lateSignals.load(),errors.load(),pendingCount.load(),waiting.load(),shown.load(),recent.load(),miss.load(),overflow.load());
        }
    }
    if(!shortcuts)return;
    static bool held[4]{};
    const int keys[]={VK_NUMPAD0,VK_NUMPAD4,VK_NUMPAD6,VK_NUMPAD5};
    for(int i=0;i<4;i++){
        bool down=(GetAsyncKeyState(keys[i])&0x8000)!=0;
        if(down && !held[i]){
            if(i==0)stop();
            else if(!pending){
                if(i==3){if(mode==Preview)stop();else preview(false);}
                else step(i==1?-1:1);
            }
        }
        held[i]=down;
    }
}
static void save(){
    const auto path=module_folder(self_module())+L"WeaponProbe-"+std::to_wstring(qpc_now())+L".csv";
    FILE* f=_wfopen(path.c_str(),L"wbx");
    if(!f){std::snprintf(status,sizeof(status),"Cannot write CSV beside addon.");return;}
    std::fputs("row,selected,pin_scope,holstered,equipped,vs,ps,rt_count,rt0_format,ds_format,depth_mode,width,height,min_depth,max_depth,indexed,count,instances,first\n",f);
    auto write=[&](const Key& k,int row,int pin){
        const auto a=base.keys.find(k),b=armed.keys.find(k);
        std::fprintf(f,"%d,%d,%s,%u,%u,0x%016llx,0x%016llx,%u,%u,%u,%u,%d,%d,%.6f,%.6f,%u,%u,%u,%u\n",
            row,int(row && row==pos+1),pin<0?"":names[pin],a==base.keys.end()?0:a->second,b==armed.keys.end()?0:b->second,
            (unsigned long long)k.vs,(unsigned long long)k.ps,k.rt,k.color,k.ds,k.z,k.w,k.h,k.lo/1e6,k.hi/1e6,k.indexed,k.n,k.instances,k.first);
    };
    for(int i=0;i<int(rows.size());++i)write(rows[i],i+1,-1);
    for(const auto& rule:pins)write(rule.k,0,rule.scope);
    const bool ok=!std::ferror(f);
    if(std::fclose(f)==0 && ok){
        std::snprintf(status,sizeof(status),"Saved filtered B list and pins beside addon. See ReShade.log.");
        logf(Log::info,"WeaponProbe CSV %s",utf8(path).c_str());
    }else std::snprintf(status,sizeof(status),"CSV write failed.");
}
static void panel(){
    if(!installed || !ImGui::CollapsingHeader("Weapon draw probe (diagnostic)",ImGuiTreeNodeFlags_DefaultOpen))return;
    std::lock_guard<std::mutex> u(uiLock);
    ImGui::PushID("WP");
    bool show=mode==Silhouette;
    if(ImGui::Checkbox("Show gun and hand silhouettes",&show)){
        stop();
        if(show){
            silhouette::gun=0;silhouette::hands=0;silhouette::shown=0;silhouette::miss=0;
            silhouette::overflow=0;silhouette::unbound=0;
            silhouette::candidates=0;silhouette::noCamera=0;silhouette::noPSO=0;
            silhouette::submittedCount=0;silhouette::otherQueue=0;silhouette::badViewport=0;
            ++silhouette::generation;
            silhouette::signals=0;silhouette::recent=0;silhouette::lateSignals=0;
            silhouette::waiting=0;silhouette::errors=0;
            silhouette::enabled=true;mode=Silhouette;
        }
    }
    if(show){
        ImGui::TextWrapped("Magenta = gun, cyan = hands. In-game Frame Warp + MFG required. Preview only. Protection is unchanged.");
        unsigned built;
        {std::lock_guard<std::mutex> l(dataLock);built=unsigned(clones.size());}
        ImGui::TextWrapped("V5  %s",stage(built));
        ImGui::Text("Mask pipelines %u, failed %u | Gun %u, hands %u",built,silhouette::failed.load(),silhouette::gun.load(),silhouette::hands.load());
        bool recentMasks=silhouette::allowRecent.load();
        if(ImGui::Checkbox("Preview recent completed masks when exact frame is unavailable",&recentMasks))
            silhouette::allowRecent=recentMasks;
        ImGui::Text("Signaled %u, recent %u, errors %u",silhouette::signals.load(),silhouette::recent.load(),silhouette::errors.load());
        ImGui::Text("Exact %u, missing %u, unbound %u, overflow %u",silhouette::shown.load(),silhouette::miss.load(),silhouette::unbound.load(),silhouette::overflow.load());
    }
    ImGui::TextWrapped("Keep the camera still. Close the overlay after each capture button. Recording starts after 3 seconds and lasts about 0.75 s.");
    if(ImGui::Button("A: Holstered"))start(1);
    ImGui::SameLine();if(ImGui::Button("B: Equipped"))start(2);
    ImGui::SameLine();if(ImGui::Button("Restore / cancel"))stop();
    if(pending){
        ImGui::Text("%c %s %.1f s",pending==1?'A':'B',mode==Collect?"recording":"starts in",std::max(0.,qpc_ms(startAt-qpc_now())*.001));
        ImGui::PopID();return;
    }
    if(mode==Preview){
        unsigned n;{std::lock_guard<std::mutex> l(dataLock);n=hits;}
        ImGui::TextColored(ImVec4(1,.65f,.2f,1),"Hiding %u rule(s), skipped %u calls. Use Restore / cancel to stop.",
            unsigned(live.size()),n);
    }else ImGui::TextWrapped("%s",status);
    ImGui::Text("Unique draws A %u   B %u   Visible list %u",unsigned(base.keys.size()),unsigned(armed.keys.size()),unsigned(rows.size()));
    ImGui::Checkbox("Numpad shortcuts (4/6 browse, 5 hide/restore, 0 cancel)",&shortcuts);
    bool changed=ImGui::Checkbox("Indexed meshes (12+)",&meshOnly);
    ImGui::SameLine();changed|=ImGui::Checkbox("Absent in A",&onlyNew);
    changed|=ImGui::Checkbox("Depth passes",&depthOnly);
    ImGui::SameLine();changed|=ImGui::Checkbox("Custom viewport depth",&ranged);
    if(changed){stop();rebuild();}
    if(!rows.empty()){
        ImGui::TextDisabled("Drag to hide immediately. Preview stays on after release.");
        int pick=pos+1;
        const bool moved=ImGui::SliderInt("Candidate",&pick,1,int(rows.size()),"%d",ImGuiSliderFlags_AlwaysClamp);
        if(moved || ImGui::IsItemActivated()){
            pos=std::clamp(pick-1,0,int(rows.size())-1);
            preview(false);
        }
        if(ImGui::Button("Previous"))step(-1);
        ImGui::SameLine();if(ImGui::Button("Next"))step(1);
        ImGui::SameLine();if(ImGui::Button("Hide selected"))preview(false);
        ImGui::SameLine();if(ImGui::Button("Restore"))stop();
        if(ImGui::Combo("Match",&scope,names,5,-1))preview(false);
        const auto& k=rows[pos];
        ImGui::Text("VS %016llx  PS %016llx",(unsigned long long)k.vs,(unsigned long long)k.ps);
        ImGui::Text("%s %u x %u  first %u   A %u / B %u",k.indexed?"Indexed":"Draw",k.n,k.instances,k.first,
            base.keys.count(k)?base.keys.at(k):0,armed.keys.at(k));
        if(k.lo>=0)ImGui::Text("%d x %d   viewport depth %.6f to %.6f",k.w,k.h,k.lo/1e6,k.hi/1e6);
        else ImGui::TextDisabled("Viewport unknown");
        ImGui::Text("RTs %u   RT0 %u   DS %u   Z %s",k.rt,k.color,k.ds,k.z==2?"write":k.z?"test":"off");
        if(ImGui::Button("Pin selected")){
            Rule rule{k,scope};
            if(!rule.matches(k) || pins.size()>=64)std::snprintf(status,sizeof(status),"Missing shader or 64 pin limit.");
            else if(std::none_of(pins.begin(),pins.end(),[&](const Rule& p){return p.scope==scope && p.matches(k);})){
                pins.push_back(rule);report("pin",rule);
            }
        }
        ImGui::SameLine();if(ImGui::Button("Export list + pins"))save();
    }else if(!armed.keys.empty())ImGui::TextWrapped("No matches. Clear filters to browse all direct draws.");
    if(!pins.empty()){
        ImGui::Text("Pinned rules: %u",unsigned(pins.size()));
        if(ImGui::Button("Hide pinned together"))preview(true);
        ImGui::SameLine();if(ImGui::Button("Undo pin")){stop();pins.pop_back();}
        ImGui::SameLine();if(ImGui::Button("Clear pins")){stop();pins.clear();}
    }
    ImGui::TextWrapped("Hide skips matching direct draws. Shared shaders may hide scenery too. Check the hands, floor and wall. Indirect events are counted only.");
    ImGui::PopID();
}
}
