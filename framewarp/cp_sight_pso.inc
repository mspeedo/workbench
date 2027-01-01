// Called under the submission's engine lease, after this slot's fence.
// Compile only on first use, format change or different HLSL. Never retain
// addresses into the engine after the lease ends.
bool ensureSightPipeline(DXGI_FORMAT format,Slot& slot,const FWApi& api){
    static uint64_t checked=0;
    static std::string activePixel,activeCompute;
    const bool same=g_dev.sightFormat==format;
    if(same && checked==fw_live::engine_generation)return bool(g_dev.sightBlit);
    checked=fw_live::engine_generation;
    if(same && g_dev.sightBlit && activePixel==api.sight_body && activeCompute==api.pack_body){
        fw_live::shader_status.store(1);
        return true;
    }
    // Format changes already drained the queue in ensure_blit_pso.
    if(!same){
        g_dev.sightFormat=format;
        g_dev.sightBlit.Reset();
        g_dev.sight_pso.Reset();
    }
    fw_live::shader_status.store(-1);
    std::string ps,cs;
    if(!fw_live::sight_sources(shaders::kSightBlit,shaders::kSightPack,api.sight_body,api.pack_body,ps,cs))
        return bool(g_dev.sightBlit);
    HMODULE dll=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll)return bool(g_dev.sightBlit);
    auto compile=reinterpret_cast<PfnD3DCompile>(GetProcAddress(dll,"D3DCompile"));
    ComPtr<ID3DBlob> code,errors;
    auto build=[&](const std::string& src,const char* name,const char* entry,const char* target){
        errors.Reset();code.Reset();
        HRESULT hr=compile ? compile(src.data(),src.size(),name,nullptr,nullptr,entry,target,
                         D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors) : E_FAIL;
        if(FAILED(hr))logf(Log::warning,"%s failed: 0x%08X %s",name,unsigned(hr),
            errors?static_cast<const char*>(errors->GetBufferPointer()):"");
        return SUCCEEDED(hr);
    };
    ComPtr<ID3D12PipelineState> blit,pack;
    if(build(ps,"sight_blit","ps_main","ps_5_1"))
        blit=make_gfx_pso(code.Get(),&format,1);
    if(blit && build(cs,"sight_pack","main","cs_5_1")){
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=g_dev.cs_rs.Get();
        desc.CS={code->GetBufferPointer(),code->GetBufferSize()};
        g_dev.dev->CreateComputePipelineState(&desc,IID_PPV_ARGS(&pack));
    }
    errors.Reset();code.Reset();FreeLibrary(dll);
    if(!blit || !pack){
        logf(Log::warning,"Reticle shader pair rejected. Retaining last compatible pair or native draws.");
        return bool(g_dev.sightBlit);
    }
    slot.retiredSight.blit=std::move(g_dev.sightBlit);
    slot.retiredSight.pack=std::move(g_dev.sight_pso);
    g_dev.sightBlit=std::move(blit);
    g_dev.sight_pso=std::move(pack);
    g_frame.sightReady=false;
    g_frame.sightStamp[0]=g_frame.sightStamp[1]=0;
    activePixel=api.sight_body;
    activeCompute=api.pack_body;
    fw_live::shader_status.store(1);
    return true;
}
