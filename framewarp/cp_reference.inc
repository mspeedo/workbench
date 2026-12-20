// Both slots lease the readback until their normal presentation fences retire.
void referenceTick(Prep& p,Frame& f,Slot& s,const cp_cal::Optic& optic,unsigned flags){
    using namespace cp_native;
    auto& a=cp_cal::pair;
    static cp_cal::Optic previous{};
    static int64_t steady=0,mx=0,my=0;
    auto reset=[&](){cp_cal::nativeToken=0;a={};steady=0;};
    if(a.started && ms_since(a.started)>3000.){reset();return;}
    if(a.ready){
        void* data=nullptr;
        const D3D12_RANGE read{0,bytes*4},none{};
        if(FAILED(a.pixels->Map(0,&read,&data))){reset();return;}
        const auto* v=static_cast<const Pixel*>(data);
        constexpr int area=W*H;
        bool done=a.fit.advance(v,v+area,v+2*area,a.glass?v+3*area:nullptr,a.sx,a.sy,a.dx,a.dy);
        a.pixels->Unmap(0,&none);
        if(!done)return;
        auto& m=cp_cal::matches[a.optic];
        auto& profile=cp_cal::profiles[a.optic];
        auto prior=cp_fit::baseline;
        for(auto& layer:prior)for(int j=0;j<3;++j)layer[j]*=profile.scale[j];
        const auto result=a.fit.finish(prior,!a.glass);
        if(result.ok){m.current=prior;m.gains=result.scale;m.valid=true;}
        logf(Log::info,"CP native sight %s | blocks %u | residual %.3f -> %.3f | outline %.2f %.2f %.2f | glass %.2f %.2f %.2f",
            result.ok?"matched":"rejected",result.blocks,result.baseline,result.error,
            result.scale[0][0],result.scale[0][1],result.scale[0][2],result.scale[1][0],result.scale[1][1],result.scale[1][2]);
        reset();return;
    }
    if(p.generated || !p.cp_src || !f.cp_color)return;
    const auto index=p.present_index;
    int64_t x=0,y=0;g_input.read(x,y);
    const bool moved=std::abs(x-mx)>2 || std::abs(y-my)>2;
    if(!a.started){
        if(!(flags&16u) || p.w<W || p.h<H){steady=0;return;}
        auto& m=cp_cal::matches[optic];
        if(m.valid || (m.retry && ms_since(m.retry)<15000.))return;
        if(!steady || optic!=previous || moved){
            steady=qpc_now();mx=x;my=y;previous=optic;return;
        }
        if(ms_since(steady)<400.)return;
        uint32_t latest=0;
        if(!camera::cp_frame(latest))return;
        if(int32_t(latest-index)<0)latest=index;
        if(uint32_t(latest-index)>8)return;
        const auto& g=s.holo[1]?s.holo[1]:s.holo[0];
        if(g->w<W || g->h<H || g->w>p.w || g->h>p.h)return;
        m.retry=qpc_now();
        a.pixels=make_buffer(bytes*4,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,
                             D3D12_RESOURCE_STATE_COPY_DEST,L"CP native sight reference");
        if(!a.pixels)return;
        a.started=m.retry;a.token=latest+2;a.optic=optic;a.w=p.w;a.h=p.h;a.glass=bool(s.holo[1]);
        a.sx=float(g->w)/p.w;a.sy=float(g->h)/p.h;
        a.dx=float((p.w-W)/2)*a.sx-float((g->w-W)/2);
        a.dy=float((p.h-H)/2)*a.sy-float((g->h-H)/2);
        cp_cal::nativeToken=(1ull<<32)|a.token;
        return;
    }
    if(!cp_cal::nativeToken.load())return; // Waiting for the reference slot fence.
    if(moved || a.w!=p.w || a.h!=p.h || int32_t(index-a.token)>0){reset();return;}
    const bool reference=index==a.token;
    if(!reference && index+1!=a.token)return;
    if(reference){
        const unsigned seen=unsigned(cp_cal::nativeToken.exchange(0)>>33);
        if(!a.clean || flags || seen!=(a.glass?3u:1u)){reset();return;}
    }else if(optic!=a.optic){reset();return;}
    s.nativeLease=a.pixels;s.nativeFinal=reference;
    for(unsigned i=reference?0u:1u;i<(reference?1u:a.glass?4u:3u);++i){
        auto* src=i<2?f.cp_color.Get():s.holo[i-2]->texture.Get();
        const auto d=src->GetDesc();
        if(d.Width<W || d.Height<H){reset();return;}
        const UINT left=UINT((d.Width-W)/2),top=(d.Height-H)/2;
        D3D12_BOX box{left,top,0,left+W,top+H,1};
        D3D12_TEXTURE_COPY_LOCATION from{},to{};
        from.pResource=src;from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.pResource=a.pixels.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint.Offset=i*bytes;
        to.PlacedFootprint.Footprint={kWarpFormat,W,H,1,W*8};
        auto rest=i<2?kNpsr:kAllSrv;
        barrier(p.L,src,rest,D3D12_RESOURCE_STATE_COPY_SOURCE);
        p.L->CopyTextureRegion(&to,0,0,0,&from,&box);
        barrier(p.L,src,D3D12_RESOURCE_STATE_COPY_SOURCE,rest);
    }
}
