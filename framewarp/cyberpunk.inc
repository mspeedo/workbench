// Only allocate and compile after a matching FP16 tag in the opt-in path.
bool ensure_cp_scene(Frame& f,bool directPQ) {
    if (!g_dev.cp_pso) {
        if (g_dev.cp_failed) return false;
        g_dev.cp_failed=true;
        HMODULE dll=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return false;
        auto compile=reinterpret_cast<PfnD3DCompile>(GetProcAddress(dll,"D3DCompile"));
        ComPtr<ID3DBlob> code,errors;
        const char* src=shaders::kCPScene;
        HRESULT hr=compile ? compile(src,std::strlen(src),"cp_scene",nullptr,nullptr,"main","cs_5_1",
                       D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors) : E_FAIL;
        if (SUCCEEDED(hr)) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
            desc.pRootSignature=g_dev.cs_rs.Get();
            desc.CS={code->GetBufferPointer(),code->GetBufferSize()};
            hr=g_dev.dev->CreateComputePipelineState(&desc,IID_PPV_ARGS(&g_dev.cp_pso));
        }
        if (FAILED(hr)) logf(Log::error,"CP2077 HUD pipeline: 0x%08X %s",unsigned(hr),
                             errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
        errors.Reset(); code.Reset(); FreeLibrary(dll);
        if (FAILED(hr)) return false;
        g_dev.cp_failed=false;
    }
    if (!f.cp_color) f.cp_color=make_texture(f.w,f.h,kWarpFormat,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                             kNpsr,L"CP2077 encoded HUD-less scene");
    if (!f.cp_hud) f.cp_hud=make_texture(f.w,f.h,kWarpFormat,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                         kAllSrv,L"Extracted HUD layer");
    if (!directPQ && !f.cp_mode) f.cp_mode=make_buffer(4,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                        D3D12_RESOURCE_STATE_COMMON,L"CP2077 colour match");
    return f.cp_color && f.cp_hud && (directPQ || f.cp_mode);
}

void cp_select(Prep& p,Frame& f) {
    // The mask must be measured against the original. Never compare a generated
    // picture with the real scene. Intermediates reuse only the adjacent mask.
    if (g_fg.cadence.original()) {
        TagEntry tag;
        auto got=pick_fg_tag(g_tags_cp,p.present_index,g_fg.cadence.place,tag);
        if ((got==FgTag::found || got==FgTag::late) && tag.snapshot &&
            tag.res->GetDesc().Width==p.w && tag.res->GetDesc().Height==p.h &&
            ms_since(tag.qpc)<100.0 && ensure_cp_scene(f,p.cp_direct)) {
            p.cp_src=tag.res;
            p.hudless=f.cp_color.Get();
            p.hud_match=2;
            ++g_fg.tag_copied;
        }
    } else if (p.generated && f.color_ok && f.last_ui_ok && f.cp_color &&
               f.color_index+1==p.present_index && f.mask_index==f.color_index &&
               ms_since(f.color_time)<100.0) {
        p.hudless=f.cp_color.Get();
        p.hud_match=1;
    }
    if (p.hudless) {
        p.hud_source=HudSource::streamline;
        p.sl_has_index=true;
        p.sl_index=p.cp_src ? p.present_index : f.color_index;
    }
}

void cp_convert(Prep& p,Frame& f,Slot& s) {
    auto* L=p.L;
    static uint64_t serial=0;
    // A scope changes the allowed HUD area, never the scene encoding.
    f.scopeMask=CpEncoding::fullscreenScope(p.cp_direct,g_settings.cp_reticle,
                                            p.by_index,p.cam_match,p.cam.vfov);
    f.scopeIndex=p.present_index;
    const unsigned cached=p.cp_direct ? 0u :
        f.cp_encoding.begin(++serial,f.color_ok && f.color_index+1==p.present_index);
    s.cp_epoch=p.cp_direct ? 0 : f.cp_encoding.epoch;
    const bool probe=cached>=CpEncoding::kVariants;
    s.held[0]=p.cp_src;
    write_srv(p.base+kCpSrv,p.cp_src.Get(),kWarpFormat);
    write_srv(p.base+kCpSrv+1,f.bb_copy.Get(),typed_format(f.format));
    write_uav(p.base+kCpUav,f.cp_color.Get(),kWarpFormat);
    write_uav_raw(p.base+kCpUav+1,probe ? f.cp_mode.Get() : nullptr,4);
    barrier(L,f.cp_color.Get(),kNpsr,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (probe) barrier(L,f.cp_mode.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    L->SetPipelineState(g_dev.cp_pso.Get());
    L->SetComputeRootDescriptorTable(1,gpu_at(p.base+kCpSrv));
    L->SetComputeRootDescriptorTable(2,gpu_at(p.base+kCpUav));
    UINT args[4]={p.w,p.h,1,0};
    // 1 selects an encoding, 0 consumes the GPU result, 2..9 supply a fixed or cached mode.
    if (!probe) args[2]=cached+2;
    L->SetComputeRoot32BitConstants(0,4,args,0);
    if (probe) {
        L->Dispatch(1,1,1);
        D3D12_RESOURCE_BARRIER sync{};
        sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
        sync.UAV.pResource=f.cp_mode.Get();
        L->ResourceBarrier(1,&sync);
        L->SetComputeRoot32BitConstant(0,0,2);
    }
    L->Dispatch((p.w+15)/16,(p.h+15)/16,1);
    barrier(L,f.cp_color.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kNpsr);
    if (probe) {
        barrier(L,f.cp_mode.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (!s.cp_readback) s.cp_readback=make_buffer(4,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,
                                                      D3D12_RESOURCE_STATE_COPY_DEST,L"CP2077 mode readback");
        if (s.cp_readback) {
            L->CopyBufferRegion(s.cp_readback.Get(),0,f.cp_mode.Get(),0,4);
            s.cp_pending=true;
        }
        barrier(L,f.cp_mode.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COMMON);
    }
    f.color_ok=true;
    f.color_index=p.present_index;
    ++g_captures[int(HudSource::streamline)];
}
