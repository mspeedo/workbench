// Build only on a compatible Cyberpunk frame with the switch on. No draw is
// redirected until a working composition PSO has been published via heartbeat.
bool ensureSightPipeline(DXGI_FORMAT format){
    if(g_dev.sightFormat==format)return bool(g_dev.sightBlit);
    // Format changes have already drained the queue in ensure_blit_pso.
    g_dev.sightFormat=format;
    g_dev.sightBlit.Reset();
    HMODULE dll=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dll)return false;
    auto compile=reinterpret_cast<PfnD3DCompile>(GetProcAddress(dll,"D3DCompile"));
    ComPtr<ID3DBlob> code,errors;
    auto build=[&](const char* src,const char* name,const char* entry,const char* target){
        errors.Reset();code.Reset();
        HRESULT hr=compile ? compile(src,std::strlen(src),name,nullptr,nullptr,entry,target,
                         D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors) : E_FAIL;
        if(FAILED(hr))logf(Log::warning,"%s failed: 0x%08X %s",name,unsigned(hr),
            errors?static_cast<const char*>(errors->GetBufferPointer()):"");
        return SUCCEEDED(hr);
    };
    if(build(shaders::kSightBlit,"sight_blit","ps_main","ps_5_1"))
        g_dev.sightBlit=make_gfx_pso(code.Get(),&format,1);
    if(g_dev.sightBlit && !g_dev.sight_pso && build(shaders::kSightPack,"sight_pack","main","cs_5_1")){
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=g_dev.cs_rs.Get();
        desc.CS={code->GetBufferPointer(),code->GetBufferSize()};
        HRESULT hr=g_dev.dev->CreateComputePipelineState(&desc,IID_PPV_ARGS(&g_dev.sight_pso));
        if(FAILED(hr))logf(Log::warning,"CP reticle packing unavailable: 0x%08X",unsigned(hr));
    }
    if(g_dev.sight_pso && !g_dev.curvePSO && build(shaders::kSightCurve,"sight_curve","main","cs_5_1")){
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature=g_dev.cs_rs.Get();
        desc.CS={code->GetBufferPointer(),code->GetBufferSize()};
        HRESULT hr=g_dev.dev->CreateComputePipelineState(&desc,IID_PPV_ARGS(&g_dev.curvePSO));
        if(FAILED(hr))logf(Log::warning,"CP curve PSO unavailable: 0x%08X",unsigned(hr));
    }
    errors.Reset();code.Reset();FreeLibrary(dll);
    if(!g_dev.sightBlit)logf(Log::warning,"CP reticle pipeline unavailable, leaving draws native");
    return bool(g_dev.sightBlit);
}
