// Split only already-extracted premultiplied HUD pixels.
// These ink bounds approximate ownership when HUD elements overlap. No depth,
// scene samples, CPU readback or changes to the game's widgets are involved.
static bool captureMarkerHUD(Prep& p,Frame& f) {
    f.markerValid=false;
    // Geometry was paired once before deciding whether to advance the HUD.
    const auto& list=f.pendingMarkers;
    if(!p.hasMarkerList) return false;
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
    struct TaggedBox {
        D3D12_BOX box;
        float wx,wy,wz;
        bool hasWorld,extra;
    };
    TaggedBox boxes[256];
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
        // Cyberpunk's curved Kiroshi HUD (PipelineState_576: kCurve = [0.009017, 0.084242])
        // bends flat ink coordinates d -> screen uv. Invert the curve on all 4 corners so
        // marker boxes align pixel-accurately even at the edges of 21:9 ultrawides.
        auto inkToScreen=[](float du,float dv,float& su,float& sv) {
            su=du; sv=dv;
            for(int it=0;it<2;++it) {
                const float cx=su-.5f, cy2=(sv-.5f)*2.f;
                su=du+(cy2*cy2)*cx*.009017f;
                sv=dv+(cx*cx*2.f)*cy2*.084242f;
            }
        };
        float sx0=1.f,sy0=1.f,sx1=0.f,sy1=0.f;
        const float cu[2]={x/w,r/w}, cv[2]={y/h,b/h};
        for(int iy=0;iy<2;++iy) for(int ix=0;ix<2;++ix) {
            float su,sv;
            inkToScreen(cu[ix],cv[iy],su,sv);
            sx0=std::min(sx0,su); sy0=std::min(sy0,sv);
            sx1=std::max(sx1,su); sy1=std::max(sy1,sv);
        }
        x=sx0*w; y=sy0*h; r=sx1*w; b=sy1*h;
        const float nx=((x+r)*.5f/w)*2.f-1.f;
        const float ny=((y+b)*.5f/h)*2.f-1.f;
        const float r2=std::min(2.f,nx*nx+ny*ny);
        const float scale=h/1440.f;
        const float padX=24.f*scale+w*.008f*(nx*nx);
        const float padYTop=44.f*scale+h*.008f*r2;
        const float padYBot=16.f*scale+h*.008f*r2;
        UINT l=UINT(std::floor(std::clamp(x-padX,0.f,w)));
        UINT t=UINT(std::floor(std::clamp(y-padYTop,0.f,h)));
        UINT rr=UINT(std::ceil(std::clamp(r+padX,0.f,w)));
        UINT bb=UINT(std::ceil(std::clamp(b+padYBot,0.f,h)));
        if(l>=rr || t>=bb) continue;
        left=std::min(left,l); top=std::min(top,t);
        right=std::max(right,rr); bottom=std::max(bottom,bb);
        TaggedBox next{D3D12_BOX{l,t,0,rr,bb,1},a.wx,a.wy,a.wz,a.hasWorld,a.extra};
        auto contains=[](const D3D12_BOX& outer,const D3D12_BOX& inner) {
            return outer.left<=inner.left && outer.right>=inner.right &&
                   outer.top<=inner.top && outer.bottom>=inner.bottom;
        };
        const unsigned start=used>8 ? used-8 : 0;
        bool dropped=false;
        for(unsigned j=used;j>start;) {
            auto& old=boxes[--j];
            // Do not hand a contained icon to another world anchor when
            // two nearby actors overlap or change draw order.
            if(old.hasWorld && next.hasWorld &&
               (old.wx!=next.wx || old.wy!=next.wy || old.wz!=next.wz))continue;
            if(contains(old.box,next.box)) {
                old.extra=old.extra && next.extra;
                if(!old.hasWorld && next.hasWorld) { old.wx=next.wx; old.wy=next.wy; old.wz=next.wz; old.hasWorld=true; }
                dropped=true;
                break;
            }
            if(contains(next.box,old.box)) {
                next.extra=old.extra && next.extra;
                if(!next.hasWorld && old.hasWorld) { next.wx=old.wx; next.wy=old.wy; next.wz=old.wz; next.hasWorld=true; }
                --used;
                if(j!=used) old=boxes[used];
            }
        }
        if(!dropped && used<256) boxes[used++]=next;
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
    const unsigned priorCount=f.priorityEpoch==f.splitEpoch ? f.markerBoxCount : 0u;
    f.markerBoxCount=cp_tracking::prioritize(boxes,used,f.markerBoxes,priorCount,64u,w,h);
    f.priorityEpoch=f.splitEpoch;
    f.markerOverflow=used>f.markerBoxCount;
    for(unsigned i=0;i<used;++i) {
        const auto& box=boxes[i].box;
        L->CopyTextureRegion(&to,box.left,box.top,0,&from,&box);
        if(i<f.markerBoxCount) {
            f.markerBoxes[i]={box.left/w,box.top/h,box.right/w,box.bottom/h,
                              boxes[i].wx,boxes[i].wy,boxes[i].wz,boxes[i].hasWorld,boxes[i].extra};
        }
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
static bool markerCamera(float* buffer,const CamParams& cam,Frame& f,const Prep& p) {
    if(!buffer) {
        if(p.trace)p.trace->wmResult="buffer";
        return false;
    }
    View phase{};
    if(p.generated || p.holdHud) {
        // Reproject from the retained camera even on a missed real picture.
        // Keep orientation/cut checks. A stall alone does not invalidate a pose.
        auto anchor=f.markerPose;
        if(p.holdHud && cam.base.t>=anchor.t) anchor.t=cam.base.t;
        if(!camera::marker_delta(anchor,cam.base,phase.yaw,phase.pitch)) {
            if(!p.holdHud || !f.hasMarkerMatrix) {
                if(p.trace)p.trace->wmResult="pose";
                return false;
            }
            if(p.trace)p.trace->wmResult="cached";
            std::memcpy(buffer+36,f.markerMatrix,sizeof f.markerMatrix);
            _mm_sfence();
            return true;
        }
    }
    CamParams source=cam;
    source.extra_yaw=0;
    source.orbit=0;
    source.pitch0=f.markerPose.ok ? f.markerPose.pitch : cam.pitch0;
    float clean[32]{},ink[32]{};
    build_matrix(clean,source,phase);
    const bool nativeProjection=nativeInk(ink,cam,f.markerUI);
    if(!nativeProjection) {
        source.pitch0-=f.markerPitch;
        View total=phase;
        total.yaw+=f.markerYaw;
        total.pitch+=f.markerPitch;
        build_matrix(ink,source,total);
    }
    if(!finite_matrix(ink)) {
        if(p.trace)p.trace->wmResult="ink_matrix";
        return false;
    }
    if(!finite_matrix(clean)) {
        if(p.trace)p.trace->wmResult="clean_matrix";
        return false;
    }
    if(p.trace)p.trace->wmResult=nativeProjection?"native":"rotation";
    // The late-latch thread rewrites only floats 0..31. The 256-byte CB
    // has room for a full ink matrix and the x,y,w columns of the clean one.
    std::memcpy(f.markerMatrix,ink,64);
    for(unsigned row=0;row<4;++row) {
        f.markerMatrix[16+row]=clean[4*row];
        f.markerMatrix[20+row]=clean[4*row+1];
        f.markerMatrix[24+row]=clean[4*row+3];
    }
    std::memcpy(buffer+36,f.markerMatrix,sizeof f.markerMatrix);
    f.hasMarkerMatrix=true;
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
    float m[32]{};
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
    float clean[32]{};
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

// Compute per-marker 6-DoF translational parallax UV shifts between the real HUD capture eye
// and the current generated frame's interpolated eye (plus next real frame's eye for endpoint repair).
// Writes boxCount=0 when standing still or on real frames so the shader stays on its 1-tap fast path.
static void uploadMarkerParallax(float* boxPtr,float outBounds[4],const CamParams& cam,const Frame& f,const Prep& p) {
    for(int i=0;i<4;++i) outBounds[i]=f.markerBounds[i];
    if(!boxPtr) return;
    boxPtr[0]=boxPtr[1]=boxPtr[2]=boxPtr[3]=0.f;
    if((!p.generated && !p.holdHud) || !f.markerBoxCount || !f.markerPose.ok || !f.markerPose.pos_ok ||
       !cam.base.ok || !cam.base.pos_ok || !(cam.vfov>0.05f && cam.aspect>0.1f)) {
        _mm_sfence();
        return;
    }
    const float* e0=f.markerPose.pos;
    const float* e1=cam.base.pos;
    const bool hasEnd=g_fg.current_ok && g_fg.current.base.ok && g_fg.current.base.pos_ok;
    const float* e2=hasEnd ? g_fg.current.base.pos : e1;
    const float d1sq=(e1[0]-e0[0])*(e1[0]-e0[0])+(e1[1]-e0[1])*(e1[1]-e0[1])+(e1[2]-e0[2])*(e1[2]-e0[2]);
    const float d2sq=(e2[0]-e0[0])*(e2[0]-e0[0])+(e2[1]-e0[1])*(e2[1]-e0[1])+(e2[2]-e0[2])*(e2[2]-e0[2]);
    if(d1sq<1e-8f && d2sq<1e-8f) {
        _mm_sfence();
        return;
    }
    const float* r=f.markerPose.right;
    const float* fv=f.markerPose.fwd;
    // REDengine Z-up: right cross forward points up.
    const float u[3]={r[1]*fv[2]-r[2]*fv[1],r[2]*fv[0]-r[0]*fv[2],r[0]*fv[1]-r[1]*fv[0]};
    const float sy=std::tan(cam.vfov*.5f), sx=sy*cam.aspect;
    if(!(sx>1e-4f && sy>1e-4f)) { _mm_sfence(); return; }
    auto shiftFor=[&](const float wp[3],const float e[3],float& du,float& dv) {
        const float d0[3]={wp[0]-e0[0],wp[1]-e0[1],wp[2]-e0[2]};
        const float d1[3]={wp[0]-e[0], wp[1]-e[1], wp[2]-e[2]};
        const float z0=d0[0]*fv[0]+d0[1]*fv[1]+d0[2]*fv[2];
        const float z1=d1[0]*fv[0]+d1[1]*fv[1]+d1[2]*fv[2];
        if(!(z0>.25f && z1>.25f)) { du=dv=0.f; return; }
        const float x0=d0[0]*r[0]+d0[1]*r[1]+d0[2]*r[2];
        const float y0=d0[0]*u[0]+d0[1]*u[1]+d0[2]*u[2];
        const float x1=d1[0]*r[0]+d1[1]*r[1]+d1[2]*r[2];
        const float y1=d1[0]*u[0]+d1[1]*u[1]+d1[2]*u[2];
        du=std::clamp(.5f*(x1/z1-x0/z0)/sx,-.15f,.15f);
        dv=std::clamp(-.5f*(y1/z1-y0/z0)/sy,-.15f,.15f);
        if(!std::isfinite(du) || !std::isfinite(dv)) du=dv=0.f;
    };
    const unsigned n=std::min(f.markerBoxCount,64u);
    bool anyShift=false;
    for(unsigned i=0;i<n;++i) {
        const auto& b=f.markerBoxes[i];
        float su=0.f,sv=0.f,eu=0.f,ev=0.f;
        if(b.hasWorld) {
            const float wp[3]={b.wx,b.wy,b.wz};
            shiftFor(wp,e1,su,sv);
            shiftFor(wp,e2,eu,ev);
            if(std::abs(su)>1e-5f || std::abs(sv)>1e-5f || std::abs(eu)>1e-5f || std::abs(ev)>1e-5f)
                anyShift=true;
        }
        float* dst=boxPtr+4u+i*8u;
        dst[0]=b.u0; dst[1]=b.v0; dst[2]=b.u1; dst[3]=b.v1;
        dst[4]=su;   dst[5]=sv;   dst[6]=eu;   dst[7]=ev;
        outBounds[0]=std::max(0.f,std::min({outBounds[0],b.u0+su,b.u0+eu}));
        outBounds[1]=std::max(0.f,std::min({outBounds[1],b.v0+sv,b.v0+ev}));
        outBounds[2]=std::min(1.f,std::max({outBounds[2],b.u1+su,b.u1+eu}));
        outBounds[3]=std::min(1.f,std::max({outBounds[3],b.v1+sv,b.v1+ev}));
    }
    boxPtr[1]=f.markerOverflow ? 1.f : 0.f;
    boxPtr[0]=anyShift ? float(n) : 0.f;
    _mm_sfence();
}
