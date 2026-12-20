// The present slot fence covers the game draw and the ensuing HDR conversion.
// Read both views from one picture. No native reticle or second rendering.
void calibrationRead(cp_cal::Readback& rb){
    if(!rb.before || !rb.after)return;
    const D3D12_RANGE read{0,cp_fit::bytes},none{0,0};
    void* a=nullptr;void* b=nullptr;
    if(SUCCEEDED(rb.before->Map(0,&read,&a))){
        if(SUCCEEDED(rb.after->Map(0,&read,&b))){
            const auto value=cp_fit::measure(static_cast<const cp_fit::Pixel*>(a),static_cast<const cp_fit::Pixel*>(b));
            auto& profile=cp_cal::profiles[rb.optic];
            if(profile.add(value))logf(Log::info,"CP reticle HDR scale RGB %.3f %.3f %.3f",
                profile.target[0],profile.target[1],profile.target[2]);
            rb.after->Unmap(0,&none);
        }
        rb.before->Unmap(0,&none);
    }
    rb.before.Reset();
}
void prepareColor(Prep& p,Frame& f,Slot& s,const cp_cal::Optic& optic,float* gains){
    auto& match=cp_cal::matches[optic];
    if(match.valid){
        cp_cal::requested=false;
        for(unsigned i=0;i<2;++i)for(unsigned j=0;j<3;++j){
            auto& current=match.current[i][j];
            current+=(match.gains[i][j]-current)*.15f;
            gains[4*i+j]=current;
        }
        return;
    }
    auto& profile=cp_cal::profiles[optic];
    profile.advance();
    for(unsigned i=0;i<2;++i)for(unsigned j=0;j<3;++j)gains[4*i+j]=cp_fit::baseline[i][j]*profile.scale[j];
    static int64_t last=0;
    if(!s.holo[0]){cp_cal::requested=false;return;}
    const auto& layer=*s.holo[0];
    if(layer.probed && layer.before && !p.generated && p.cp_src && f.cp_color && layer.index==p.present_index){
        auto& rb=s.calibration;
        if(!rb.after)rb.after=make_buffer(cp_fit::bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,
                                         D3D12_RESOURCE_STATE_COPY_DEST,L"CP passive exposure");
        if(rb.after){
            rb.optic=optic;rb.before=layer.before;
            cp_cal::crop(p.L,f.cp_color.Get(),rb.after.Get(),p.w,p.h,kNpsr);
        }
    }
    // Recheck settled profiles in short bursts without probing generated frames.
    const double interval=profile.settled && !profile.count ? 4000. : 500.;
    if(!last || ms_since(last)>=interval){last=qpc_now();cp_cal::requested=true;}
}
