// Included in hud_capture.cpp. Prepare exclusively for known STALKER 2
// color pipelines while the original subobject pointers are still valid.
static ID3D12PipelineState* make_s2_tint(device* dev,pipeline_layout layout,pipeline original,
                                         uint32_t count,const pipeline_subobject* parts) {
    if (!layout.handle || !count || count>128) return nullptr;
    static const std::vector<uint8_t> code=[] {
        std::vector<uint8_t> bytes;
        auto dll=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return bytes;
        auto compile=reinterpret_cast<decltype(&D3DCompile)>(GetProcAddress(dll,"D3DCompile"));
        constexpr char shader[]="float4 main():SV_Target0{return float4(3.0,0.015,2.0,1);}";
        ID3DBlob* data=nullptr;
        if (compile && SUCCEEDED(compile(shader,sizeof(shader)-1,"S2 highlight",nullptr,nullptr,"main",
                                         "ps_5_1",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&data,nullptr))) {
            const auto* p=static_cast<const uint8_t*>(data->GetBufferPointer());
            bytes.assign(p,p+data->GetBufferSize());
            data->Release();
        }
        FreeLibrary(dll);
        return bytes;
    }();
    if (code.empty()) return nullptr;
    shader_desc pixel{};
    pixel.code=code.data(); pixel.code_size=code.size();
    blend_desc blend{};
    blend.render_target_write_mask[0]=7;
    for (unsigned i=1;i<8;++i) blend.render_target_write_mask[i]=0;
    depth_stencil_desc depth{};
    bool has_depth=false,has_blend=false;
    std::vector<pipeline_subobject> copy(parts,parts+count);
    for (auto& part:copy) {
        if (!part.data || !part.count) continue;
        if (part.type==pipeline_subobject_type::pixel_shader) part.data=&pixel;
        if (part.type==pipeline_subobject_type::blend_state) { part.data=&blend; has_blend=true; }
        if (part.type==pipeline_subobject_type::depth_stencil_state) {
            depth=*static_cast<const depth_stencil_desc*>(part.data);
            if (depth.depth_enable && depth.depth_write_mask) depth.depth_func=compare_op::equal;
            depth.depth_write_mask=false;
            depth.front_stencil_write_mask=depth.back_stencil_write_mask=0;
            part.data=&depth;
            has_depth=true;
        }
    }
    pipeline overlay{};
    if (!has_depth || !has_blend || !dev->create_pipeline(layout,count,copy.data(),&overlay)) return nullptr;
    // Keep the diagnostic PSO alive exactly as long as its original PSO.
    static constexpr GUID tint_id={0xe53a7ba6,0x5bb4,0x4e49,{0xb7,0xc4,0x81,0xd0,0x68,0x37,0x2a,0x79}};
    auto* pso=reinterpret_cast<ID3D12PipelineState*>(overlay.handle);
    auto* owner=reinterpret_cast<ID3D12PipelineState*>(original.handle);
    const auto hr=owner->SetPrivateDataInterface(tint_id,pso);
    dev->destroy_pipeline(overlay);
    return SUCCEEDED(hr)?pso:nullptr;
}
