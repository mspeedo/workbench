static void observeDepth(command_list* cmd,uint32_t count,const resource* objects,
                         const resource_usage*,const resource_usage*){
    if(!active() || !silhouette::directMode.load())return;
    auto& s=recording(cmd);
    if(!s.depthSource)return;
    for(uint32_t i=0;i<count;++i)if(!objects || objects[i].handle==s.depthSource){
        ++silhouette::changed;s.depthSource=0;break;
    }
}
static void finishDepth(command_list* cmd){
    if(!active() || !silhouette::directMode.load())return;
    auto& s=recording(cmd);
    if(!s.depthSource)return;
    auto* src=reinterpret_cast<ID3D12Resource*>(s.depthSource);
    s.depthSource=0;
    auto layer=s.directLayer.lock();
    if(!layer || s.conflict || layer->list!=cmd->get_native())return;
    ++silhouette::closed;
    auto* dev=reinterpret_cast<ID3D12Device*>(cmd->get_device()->get_native());
    auto* list=reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
    auto d=src->GetDesc();
    if(d.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE){++silhouette::denied;return;}
    if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.MipLevels!=1 || d.DepthOrArraySize!=1 ||
       d.SampleDesc.Count!=1 || d.Width<layer->w || d.Height<layer->h ||
       !(d.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL) || d.Format!=DXGI_FORMAT_R32G8X24_TYPELESS ||
       !silhouette::directRoot || !silhouette::directPSO){
        if(!silhouette::unsupported.fetch_add(1))logf(Log::info,"DirectDepth unavailable format=%u flags=%u size=%ux%u",
            unsigned(d.Format),unsigned(d.Flags),unsigned(d.Width),d.Height);
        return;
    }
    auto& pass=layer->direct;
    if(!pass || pass.use_count()!=1){
        auto tmp=std::make_shared<silhouette::Direct>();
        if(!tmp->init(dev)){++silhouette::unsupported;return;}
        pass=tmp;
    }
    pass->record(dev,list,src,layer->w,layer->h,silhouette::directRoot.Get(),silhouette::directPSO.Get());
    layer->recordedDirect=true;
    ++silhouette::submittedDirect;
}
