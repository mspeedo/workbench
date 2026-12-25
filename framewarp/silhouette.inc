// Included inside weapon_probe. Recreate only the two confirmed pass types.
// Keep the original root signature, geometry shaders, input layout and rasterizer.
static std::unordered_map<U,silhouette::ComPtr<ID3D12PipelineState>> clones;
static thread_local bool cloning=false;
static silhouette::ComPtr<ID3D12PipelineState> makeMask(device* dev,pipeline_layout layout,
        uint32_t count,const pipeline_subobject* sub,unsigned kind){
    using T=pipeline_subobject_type;
    auto* native=reinterpret_cast<ID3D12Device*>(dev->get_native());
    const char* label=kind==1?"gun":"hand";
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature=reinterpret_cast<ID3D12RootSignature*>(layout.handle);
    std::vector<D3D12_INPUT_ELEMENT_DESC> input;
    const rasterizer_desc* raster=nullptr;
    unsigned samples=1;
    for(unsigned i=0;i<count;++i){
        const auto& s=sub[i];
        if(!s.count || !s.data)continue;
        if(s.type==T::vertex_shader || s.type==T::geometry_shader){
            auto& stage=s.type==T::vertex_shader?d.VS:d.GS;
            const auto& shader=*static_cast<const shader_desc*>(s.data);
            stage={shader.code,shader.code_size};
        }else if(s.type==T::sample_count)samples=*static_cast<const unsigned*>(s.data);
        else if(s.type==T::rasterizer_state)raster=static_cast<const rasterizer_desc*>(s.data);
        else if(s.type==T::input_layout){
            auto elements=static_cast<const input_element*>(s.data);
            for(unsigned j=0;j<s.count;++j){
                const auto& e=elements[j];
                input.push_back({e.semantic?e.semantic:"TEXCOORD",e.semantic?e.semantic_index:e.location,
                    static_cast<DXGI_FORMAT>(e.format),e.buffer_binding,e.offset,
                    e.instance_step_rate?D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA:D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                    e.instance_step_rate});
            }
        }
    }
    if(!native || !d.VS.pShaderBytecode || samples!=1){
        logf(Log::warning,"WeaponProbe %s unsupported: device=%d VS=%zu samples=%u",label,int(native!=nullptr),d.VS.BytecodeLength,samples);
        return {};
    }
    d.InputLayout={input.data(),UINT(input.size())};
    const bool dxil=probe_pso::modern(d.VS);
    probe_pso::configure(d,kind,dxil);
    if(raster){
        auto& r=d.RasterizerState;
        r.CullMode=raster->cull_mode==cull_mode::front?D3D12_CULL_MODE_FRONT:
            raster->cull_mode==cull_mode::back?D3D12_CULL_MODE_BACK:D3D12_CULL_MODE_NONE;
        r.FrontCounterClockwise=raster->front_counter_clockwise;
        r.DepthClipEnable=raster->depth_clip_enable;
        r.DepthBias=INT(raster->depth_bias);r.DepthBiasClamp=raster->depth_bias_clamp;
        r.SlopeScaledDepthBias=raster->slope_scaled_depth_bias;
    }
    silhouette::ComPtr<ID3D12PipelineState> result;
    cloning=true;
    const HRESULT hr=native->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(result.GetAddressOf()));
    cloning=false;
    logf(SUCCEEDED(hr)?Log::info:Log::warning,
         "Weapon protection %s native PSO hr=0x%08X %s VS=%zu GS=%zu inputs=%u root=%d samples=%u",
         label,unsigned(hr),dxil?"DXIL":"DXBC",d.VS.BytecodeLength,d.GS.BytecodeLength,
         d.InputLayout.NumElements,int(d.pRootSignature!=nullptr),samples);
    return result;
}
static void targets(command_list* cmd,uint32_t n,const resource_view* rt,resource_view ds){
    if(!silhouette::enabled.load() || t_own_commands)return;
    auto& s=recording(cmd);s.dsv={};
    if(n!=4 || !rt || !ds.handle)return;
    for(unsigned i=0;i<4;i++){
        if(!rt[i].handle)return;
        s.colors[i].ptr=rt[i].handle;
    }
    s.dsv.ptr=ds.handle;
}
static bool beginPass(command_list* cmd,uint32_t,const render_pass_render_target_desc*,
                      const render_pass_depth_stencil_desc*,render_pass_flags){
    // Changing attachments inside an explicit render pass is invalid.
    targets(cmd,0,nullptr,{});return false;
}
static bool endPass(command_list* cmd){targets(cmd,0,nullptr,{});return false;}
using SubmitFn=void (STDMETHODCALLTYPE*)(ID3D12CommandQueue*,UINT,ID3D12CommandList* const*);
static SubmitFn submitOriginal=nullptr;
static void STDMETHODCALLTYPE afterBatch(ID3D12CommandQueue* queue,UINT n,ID3D12CommandList* const* batch){
    submitOriginal(queue,n,batch);
    if(silhouette::pendingCount.load())silhouette::complete(queue,n,batch);
}
static void execute(command_queue* q,command_list* cmd){
    if(t_own_commands || !silhouette::queueId.load())return;
    auto* native=reinterpret_cast<ID3D12CommandQueue*>(q->get_native());
    if(!native || !silhouette::arm(cmd->get_native(),native))return;
    // Install once, only when the weapon pass actually records its first layer.
    // ID3D12CommandQueue slot 10 is ExecuteCommandLists. Other implementations
    // can still publish completed layers via command-list reset.
    static std::once_flag once;
    std::call_once(once,[native]{
        void* entry=(*reinterpret_cast<void***>(native))[10];
        const bool ok=hooks::hook_function(entry,reinterpret_cast<void*>(&afterBatch),
            reinterpret_cast<void**>(&submitOriginal),"WeaponProbe post-submit");
        logf(Log::info,"Weapon protection completion path: %s",ok?"producer fence":"reset fence only");
    });
}
#include "native_capture.inc"
static bool replay(command_list* cmd,const State& s,const Key& k,ID3D12PipelineState* clone,
                   int32_t base,uint32_t firstInstance){
    auto* list=reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
    auto* dev=reinterpret_cast<ID3D12Device*>(cmd->get_device()->get_native());
    uint32_t token=0;
    if(!dev || !list || list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT ||
       !s.dsv.ptr || !s.original || !clone){
        ++silhouette::unbound;return false;
    }
    if(!camera::cp_frame(token)){++silhouette::noCamera;return false;}
    bool clear=false;
    auto layer=silhouette::target(dev,cmd->get_native(),token,k.w,k.h,clear);
    if(!layer){++silhouette::overflow;return false;}
    const auto drawOriginal=[&]{list->DrawIndexedInstanced(k.n,k.instances,k.first,base,firstInstance);};
    // Issue the game's draw once. Replay against the resulting depth with
    // EQUAL, no depth/stencil writes and only our private R8 target bound.
    drawOriginal();
    auto rtv=layer->heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource=layer->image.Get();b.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    b.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
    list->ResourceBarrier(1,&b);
    const float zero[4]={};
    if(clear)list->ClearRenderTargetView(rtv,zero,0,nullptr);
    list->OMSetRenderTargets(1,&rtv,FALSE,&s.dsv);
    list->SetPipelineState(clone);
    drawOriginal();
    list->SetPipelineState(reinterpret_cast<ID3D12PipelineState*>(s.original));
    list->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
    if(silhouette::directMode.load()){
        ++layer->draws;
        auto& state=recording(cmd);
        resource_view view{};view.handle=s.dsv.ptr;
        const U src=cmd->get_device()->get_resource_from_view(view).handle;
        if(!src || (state.firstSource && state.firstSource!=src)){
            ++silhouette::conflicts;state.conflict=true;
        }
        state.firstSource=state.depthSource=src;state.directLayer=layer;
    }else captureDepth(cmd,list,dev,s,*layer);
    list->OMSetRenderTargets(4,s.colors,FALSE,&s.dsv);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    list->ResourceBarrier(1,&b);
    if(part(k)==1)++silhouette::gun;else ++silhouette::hands;
    return true;
}
