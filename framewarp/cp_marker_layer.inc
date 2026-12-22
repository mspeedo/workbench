// Split only already-extracted premultiplied HUD pixels.
// These ink bounds approximate ownership when HUD elements overlap. No depth,
// scene samples, CPU readback or changes to the game's widgets are involved.
static bool captureMarkerHUD(Prep& p,Frame& f) {
    f.markerValid=false;
    cp_engine::MarkerList list;
    // ink paint records the latest Streamline index while preparing UI.
    // Offset geometry and its projection together, never the displayed scene.
    p.markerStage=2;
    if(!cp_engine::marker_regions(p.present_index,list,p.markerAvailable)) return false;
    p.markerStage=3;
    p.markerSource=list.token;
    p.markerCandidates=list.count;
    const float w=float(p.w),h=float(p.h);
    const bool valid=list.width>0 && list.height>0 && std::abs(list.width*h/(list.height*w)-1.f)<.03f;
    const float sx=valid?w/list.width:1.f,sy=valid?h/list.height:1.f;
    static bool loggedCanvas=false;
    if(!loggedCanvas && list.count) {
        loggedCanvas=true;
        logf(Log::info,"CP world marker canvas %.0fx%.0f -> output %.0fx%.0f (scale %.4f, %.4f, %s)",
             list.width,list.height,w,h,sx,sy,valid?"matched":"unscaled");
    }
    D3D12_BOX boxes[256]{};
    unsigned used=0;
    UINT left=p.w,top=p.h,right=0,bottom=0;
    // Text records supply the baseline/translation but no glyph extents.
    // Conservative short-distance-label estimate, measured in 1440p pixels.
    for(unsigned i=0;i<list.count;++i) {
        const auto& a=list.regions[i];
        float x=a.x0*sx,y=a.y0*sy,r=a.x1*sx,b=a.y1*sy;
        if(a.text) {
            float scale=h/1440.f;
            x-=(a.chatter?155:58)*scale; r+=(a.chatter?260:110)*scale;
            y-=32*scale; b+=42*scale;
        }
        if(!(r>x && b>y && r-x<w*.18f && b-y<h*.22f)) continue;
        // Cyberpunk's curved Kiroshi HUD shifts rendered marker pixels away from flat ink
        // vertex coordinates near the outer edges (especially on 21:9). Grow copy padding
        // radially toward the border; static HUD pixels inside the box remain protected.
        const float nx=((x+r)*.5f/w)*2.f-1.f;
        const float ny=((y+b)*.5f/h)*2.f-1.f;
        const float r2=std::min(2.f,nx*nx+ny*ny);
        const float padX=2.f+w*.035f*(nx*nx);
        const float padY=2.f+h*.030f*r2;
        UINT l=UINT(std::floor(std::clamp(x-padX,0.f,w)));
        UINT t=UINT(std::floor(std::clamp(y-padY,0.f,h)));
        UINT rr=UINT(std::ceil(std::clamp(r+padX,0.f,w)));
        UINT bb=UINT(std::ceil(std::clamp(b+padY,0.f,h)));
        if(l>=rr || t>=bb) continue;
        // Repeated glyphs in a batch can share identical ink bounds.
        if(used && boxes[used-1].left==l && boxes[used-1].top==t &&
           boxes[used-1].right==rr && boxes[used-1].bottom==bb) continue;
        left=std::min(left,l); top=std::min(top,t);
        right=std::max(right,rr); bottom=std::max(bottom,bb);
        boxes[used++]={l,t,0,rr,bb,1};
    }
    if(!used) return false;
    p.markerBoxes=used;
    p.markerStage=4;
    if(!f.markerHUD) f.markerHUD=make_texture(p.w,p.h,kWarpFormat,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,
                                              kAllSrv,L"CP2077 world marker HUD");
    if(!f.markerHUD) return false;
    const auto dst=f.markerHUD.Get(),src=f.cp_hud.Get();
    auto L=p.L;
    auto rtv=rtv_at(kSlots+kPSlots+2*kSlots+UINT(p.slot_index));
    g_dev.dev->CreateRenderTargetView(dst,nullptr,rtv);
    barrier(L,dst,kAllSrv,D3D12_RESOURCE_STATE_RENDER_TARGET);
    const float zero[4]={};
    // Bound all shader reads, including bilinear taps. Clear the current
    // footprint plus guard texels so no pixels from older frames can leak.
    f.markerBounds[0]=std::max(0.f,left-1.f)/w;
    f.markerBounds[1]=std::max(0.f,top-1.f)/h;
    f.markerBounds[2]=std::min(w,right+1.f)/w;
    f.markerBounds[3]=std::min(h,bottom+1.f)/h;
    const D3D12_RECT clearRect{std::max(0L,LONG(left)-2),std::max(0L,LONG(top)-2),
        std::min(LONG(p.w),LONG(right)+2),std::min(LONG(p.h),LONG(bottom)+2)};
    L->ClearRenderTargetView(rtv,zero,1,&clearRect);
    barrier(L,dst,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
    barrier(L,src,kAllSrv,D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION to{},from{};
    to.pResource=dst;from.pResource=src;
    to.Type=from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    for(unsigned i=0;i<used;++i) {
        const auto& box=boxes[i];
        L->CopyTextureRegion(&to,box.left,box.top,0,&from,&box);
    }
    barrier(L,src,D3D12_RESOURCE_STATE_COPY_SOURCE,kAllSrv);
    barrier(L,dst,D3D12_RESOURCE_STATE_COPY_DEST,kAllSrv);
    f.markerToken=p.present_index;
    f.markerUI=list.ui;
    f.markerPose=camera::pose_of(p.cam);
    f.markerYaw=p.cam.cp_lead_yaw;
    f.markerPitch=p.cam.cp_lead_pitch;
    f.markerValid=true;
    return true;
}

// Map a render ray to the UI projection that placed the captured geometry.
// The render pose already includes Draw Ahead and the generated-frame turn.
// Neither angle should be added again when using this mapping.
static bool nativeInk(float* m,const CamParams& cam,const cp_engine::MarkerCamera& ui) {
    const auto& pose=cam.base;
    if(!ui.stamp || !pose.ok || pose.axis!=2 || pose.up_side<0 || cam.aspect<=0) return false;
    const float sy=std::tan(cam.vfov*.5f),sx=sy*cam.aspect;
    if(!(std::abs(ui.x*sx-1)<.15f && std::abs(ui.y*sy-1)<.15f)) return false;
    const auto* r=pose.right;
    const auto* f=pose.fwd;
    // REDengine is Z-up. Right cross forward points up.
    const float u[]={r[1]*f[2]-r[2]*f[1],r[2]*f[0]-r[0]*f[2],r[0]*f[1]-r[1]*f[0]};
    const float* basis[]={r,u,f};
    const float scale[]={sx,sy,1};
    float result[16]{};
    for(unsigned i=0;i<3;++i) {
        const auto dotUI=[&](unsigned j) {
            const auto v=basis[i],a=ui.axis[j];
            return (v[0]*a[0]+v[1]*a[1]+v[2]*a[2])*scale[i];
        };
        const float z=dotUI(2);
        if(i==2 && !(z>.92f)) return false;
        auto row=result+(i==2?12:i*4);
        row[0]=ui.x*dotUI(0)+ui.ox*z;
        row[1]=ui.y*dotUI(1)+ui.oy*z;
        row[3]=z;
    }
    for(float a:result) if(!std::isfinite(a)) return false;
    std::memcpy(m,result,sizeof result);
    return true;
}

// The HUD belongs to the last real token. A generated frame's Latewarp
// matrix only reaches its interpolated render camera. Complete the turn
// back to the real render camera, then to that token's pre-lead ink pose.
static bool markerCamera(float* buffer,const CamParams& cam,const Frame& f,const Prep& p) {
    if(!buffer) return false;
    View phase{};
    if(p.generated) {
        if(!camera::marker_delta(f.markerPose,cam.base,phase.yaw,phase.pitch)) return false;
    }
    CamParams source=cam;
    source.extra_yaw=0;
    source.orbit=0;
    source.pitch0=f.markerPose.ok ? f.markerPose.pitch : cam.pitch0;
    float clean[32],ink[32];
    build_matrix(clean,source,phase);
    if(!nativeInk(ink,cam,f.markerUI)) {
        source.pitch0-=f.markerPitch;
        View total=phase;
        total.yaw+=f.markerYaw;
        total.pitch+=f.markerPitch;
        build_matrix(ink,source,total);
    }
    if(!finite_matrix(ink) || !finite_matrix(clean)) return false;
    // The late-latch thread rewrites only floats 0..31. The 256-byte CB
    // has room for a full ink matrix and the x,y,w columns of the clean one.
    std::memcpy(buffer+36,ink,64);
    for(unsigned row=0;row<4;++row) {
        buffer[52+row]=clean[4*row];
        buffer[56+row]=clean[4*row+1];
        buffer[60+row]=clean[4*row+3];
    }
    _mm_sfence();
    return true;
}

// Generated color can contain UI from either endpoint. Estimate where the
// next unpredicted ink view samples the previous marker layer. Pack a 3x3
// rotation homography normalized to H22=1 in the unused compose constants.
static bool markerEndpoint(float* h,const Frame& f,const Prep& p) {
    if(!p.generated || !g_fg.current_ok || !g_fg.current.base.ok ||
       p.cam_match!=2 || p.cam.index!=p.present_index) return false;
    const auto& end=g_fg.current.base;
    View delta{};
    if(!camera::marker_delta(f.markerPose,end,delta.yaw,delta.pitch)) return false;
    delta.yaw+=f.markerYaw-end.cp_lead_yaw;
    delta.pitch+=f.markerPitch-end.cp_lead_pitch;
    CamParams source=g_fg.current;
    source.pitch0=f.markerPose.pitch-f.markerPitch;
    source.orbit=source.extra_yaw=0;
    float m[32];
    build_matrix(m,source,delta);
    const float w=m[11]+m[15];
    if(!finite_matrix(m) || !(w>.85f)) return false;
    h[0]=m[0]/w; h[1]=m[4]/w; h[2]=(m[8]+m[12])/w; h[3]=m[3]/w;
    h[4]=m[1]/w; h[5]=m[5]/w; h[6]=(m[9]+m[13])/w; h[7]=m[7]/w;
    return true;
}

// When there are no marker draws, provide just the clean-scene transform.
// Use the actual interpolated render pose, without the UI projection offset.
static bool staticHudCamera(float* buffer,const CamParams& cam) {
    if(!buffer || !g_fg.prev_ok || !g_fg.current_ok) return false;
    const auto& base=g_fg.prev.base;
    View phase{};
    if(!camera::marker_delta(base,cam.base,phase.yaw,phase.pitch)) return false;
    CamParams source=cam;
    source.pitch0=base.pitch;
    source.orbit=source.extra_yaw=0;
    float clean[32];
    build_matrix(clean,source,phase);
    if(!finite_matrix(clean)) return false;
    for(unsigned row=0;row<4;++row) {
        buffer[52+row]=clean[4*row];
        buffer[56+row]=clean[4*row+1];
        buffer[60+row]=clean[4*row+3];
    }
    _mm_sfence();
    return true;
}
