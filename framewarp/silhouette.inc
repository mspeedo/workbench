// Included inside weapon_probe. Recreate only the two confirmed pass types.
// Keep the original root signature, geometry shaders, input layout and rasterizer.
static std::unordered_map<U,silhouette::ComPtr<ID3D12PipelineState>> clones;
static thread_local bool cloning=false;
static silhouette::ComPtr<ID3D12PipelineState> makeMask(device* dev,pipeline_layout layout,
        uint32_t count,const pipeline_subobject* sub,unsigned kind){
    using T=pipeline_subobject_type;
    using Microsoft::WRL::ComPtr;
    const char* source=kind==1?"float main():SV_Target0{return 1.0;}":"float main():SV_Target0{return 0.5;}";
    HMODULE dll=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll)return {};
    auto compile=reinterpret_cast<decltype(&D3DCompile)>(GetProcAddress(dll,"D3DCompile"));
    ComPtr<ID3DBlob> code;
    const HRESULT hr=compile?compile(source,std::strlen(source),nullptr,nullptr,nullptr,"main","ps_5_1",
        D3DCOMPILE_OPTIMIZATION_LEVEL3,0,code.GetAddressOf(),nullptr):E_FAIL;
    if(FAILED(hr)){FreeLibrary(dll);return {};}
    shader_desc ps{};ps.code=code->GetBufferPointer();ps.code_size=code->GetBufferSize();
    depth_stencil_desc depth{};depth.depth_enable=true;depth.depth_write_mask=false;
    depth.depth_func=compare_op::equal;depth.stencil_enable=false;
    blend_desc blend{};blend.blend_enable[0]=false;blend.render_target_write_mask[0]=1;
    format color=format::r8_unorm;
    std::vector<pipeline_subobject> desc;
    bool single=true;
    for(unsigned i=0;i<count;++i){
        auto s=sub[i];
        if(s.type==T::pixel_shader || s.type==T::blend_state || s.type==T::depth_stencil_state ||
           s.type==T::render_target_formats)continue;
        if(s.type==T::sample_count && s.count && s.data && *static_cast<const unsigned*>(s.data)!=1)single=false;
        desc.push_back(s);
    }
    desc.push_back({T::pixel_shader,1,&ps});
    desc.push_back({T::depth_stencil_state,1,&depth});
    desc.push_back({T::blend_state,1,&blend});
    desc.push_back({T::render_target_formats,1,&color});
    pipeline p{};
    cloning=true;
    bool ok=single && dev->create_pipeline(layout,uint32_t(desc.size()),desc.data(),&p);
    cloning=false;
    code.Reset();FreeLibrary(dll);
    if(!ok || !p.handle)return {};
    ComPtr<ID3D12PipelineState> result;
    result.Attach(reinterpret_cast<ID3D12PipelineState*>(p.handle));
    return result;
}
static void targets(command_list* cmd,uint32_t n,const resource_view* rt,resource_view ds){
    if(!silhouette::enabled.load() || t_own_commands)return;
    std::lock_guard<std::mutex> l(dataLock);
    auto& s=lists[cmd];s.dsv={};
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
static void execute(command_queue* q,command_list* cmd){
    if(!t_own_commands && silhouette::queueId.load())silhouette::submitted(cmd->get_native(),q->get_native());
}
static bool replay(command_list* cmd,const State& s,const Key& k,ID3D12PipelineState* clone,
                   int32_t base,uint32_t firstInstance){
    auto* list=reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
    auto* dev=reinterpret_cast<ID3D12Device*>(cmd->get_device()->get_native());
    uint32_t token=0;
    if(!dev || !list || list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT ||
       !s.dsv.ptr || !s.original || !clone || !camera::cp_frame(token)){
        ++silhouette::unbound;return false;
    }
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
    b.Transition.StateBefore=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    b.Transition.StateAfter=D3D12_RESOURCE_STATE_RENDER_TARGET;
    list->ResourceBarrier(1,&b);
    const float zero[4]={};
    if(clear)list->ClearRenderTargetView(rtv,zero,0,nullptr);
    list->OMSetRenderTargets(1,&rtv,FALSE,&s.dsv);
    list->SetPipelineState(clone);
    drawOriginal();
    list->SetPipelineState(reinterpret_cast<ID3D12PipelineState*>(s.original));
    list->OMSetRenderTargets(4,s.colors,FALSE,&s.dsv);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    list->ResourceBarrier(1,&b);
    if(part(k)==1)++silhouette::gun;else ++silhouette::hands;
    return true;
}
