// The camera of the real picture whose clean scene is under the mask
// must match the preceding endpoint of the interpolation interval.
bool cp_fast_ready(Prep& p,Frame& f,const CamParams& cam) {
    if (!p.hud_used || !p.hudless || !f.last_ui || !f.mask_count ||
        !f.cp_active || !g_settings.cp_fast || cam.direct || cam.orbit!=0 ||
        !g_settings.fg_subpixel || g_settings.debug_view!=0) return false;
    float ref[32]={};
    if (p.generated) {
        if (!g_fg.prev_ok || !g_fg.prev.base.ok || !cam.base.ok ||
            std::fabs(cam.vfov-g_fg.prev.vfov)>.01f ||
            f.color_index+1!=p.present_index || f.mask_index!=f.color_index) return false;
        camera::Motion motion;
        camera::MotionOptions options;
        options.in_game=true;
        if (!camera::motion_at(cam.base.t,g_fg.prev.base,false,motion,options) ||
            !motion.sampled || motion.known!=cam.base.t ||
            std::hypot(motion.yaw,motion.pitch)>.25f) return false;
        View turn;
        turn.yaw=motion.yaw;
        turn.pitch=motion.pitch;
        CamParams prev_cam=g_fg.prev;
        prev_cam.aspect=cam.aspect;
        prev_cam.extra_yaw=0.f;
        build_matrix(ref,prev_cam,turn);
        if (!finite_matrix(ref)) return false;
    } else {
        for (int i=0;i<4;i++) ref[5*i]=1.f;
    }
    const DXGI_FORMAT rt_fmt=typed_format(f.format);
    if (!g_dev.cp_fast_pso || g_dev.cp_fast_format!=rt_fmt) {
        if (g_dev.cp_fast_failed && g_dev.cp_fast_format==rt_fmt) return false;
        if (g_dev.cp_fast_pso) wait_idle();
        g_dev.cp_fast_pso.Reset();
        g_dev.cp_fast_format=rt_fmt;
        g_dev.cp_fast_failed=true;
        HMODULE dll=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return false;
        auto compile=reinterpret_cast<PfnD3DCompile>(GetProcAddress(dll,"D3DCompile"));
        ComPtr<ID3DBlob> code,errors;
        const char* src=shaders::kBlit;
        HRESULT hr=compile ? compile(src,std::strlen(src),"cp_blit",nullptr,nullptr,"ps_cp","ps_5_1",
                       D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors) : E_FAIL;
        if (SUCCEEDED(hr)) g_dev.cp_fast_pso=make_gfx_pso(code.Get(),&rt_fmt,1);
        if (!g_dev.cp_fast_pso) logf(Log::error,"CP2077 fast HUD pipeline: %s",
                             errors ? static_cast<const char*>(errors->GetBufferPointer()) : "unavailable");
        errors.Reset(); code.Reset(); FreeLibrary(dll);
        if (!g_dev.cp_fast_pso) return false;
        g_dev.cp_fast_failed=false;
    }
    // b1 is a slot-private 256-byte upload. NGX only uses the first 128.
    std::memcpy(p.slot->matrix_ptr+36,ref,16*sizeof(float));
    const UINT base=p.base+kBlitSrv;
    write_srv(base+1,p.hudless,kWarpFormat);
    write_srv(base+2,p.masked ? f.mask.Get() : nullptr,kMaskFormat);
    write_srv(base+5,f.last_ui.Get(),kMaskFormat);
    D3D12_SHADER_RESOURCE_VIEW_DESC count{};
    count.Format=DXGI_FORMAT_R32_UINT;
    count.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
    count.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    count.Buffer.NumElements=2;
    g_dev.dev->CreateShaderResourceView(f.mask_count.Get(),&count,cpu_at(base+3));
    return true;
}
