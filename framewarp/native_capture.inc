// Take one snapshot after the predicted last depth-writing draw. Later matches
// invalidate the snapshot. Do not copy per draw, or guess a state at list close.
static void captureDepth(command_list* cmd,ID3D12GraphicsCommandList* list,ID3D12Device* dev,
                         const State& s,silhouette::Layer& a){
    ++a.draws;
    if((a.token&7u)!=0 || a.draws!=silhouette::expected.load())return;
    resource_view view{};view.handle=s.dsv.ptr;
    auto res=cmd->get_device()->get_resource_from_view(view);
    if(!res.handle){++silhouette::unsupported;return;}
    auto* src=reinterpret_cast<ID3D12Resource*>(res.handle);
    silhouette::captureRaw(list,dev,src,a);
}
