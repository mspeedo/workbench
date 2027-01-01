// Recorded only on the game's present thread. Do not retain native objects.
// A missing finish event remains explicit rather than shifting later IDs.
struct PresentRow {
    fw_record::Event integration{};
    char engine_commit[41]{};
    double overrun=-99999.;
    unsigned wmActive=0,wmStage=0,wmFlags=0,wmSource=0,wmRegions=0,wmBoxes=0,wmAvailable=0;
    const char* wmResult="inactive";
    bool wmOwnerChanged=false,cpMenu=false,pitchDelayed=false; int directRotation=0;
    const char* aimSource="none";
    unsigned wmToken=0,colorToken=0,maskToken=0,retainedBoxes=0;
    uint64_t hudSerial=0,hudPrevious=0,hudEpoch=0;
    unsigned hudMisses=0;
    bool exact=false,held=false,composed=false,hudFallback=false,hudReady=false,markerList=false;
    int64_t packet=0,paceStart=0,deadline=0,flushStart=0,flushEnd=0,fenceStart=0,fenceEnd=0;
    double gpu[3]={-1,-1,-1};
    uint64_t frame=0;
    int64_t entry=0,sample=0,submit=0,finish=0,marker=0;
    unsigned index=0,place=0,size=0,buffer=0;
    int fg=0,indexed=0,reported=0,generated=-1,matched=0,timed=0,warped=0,route=-1;
    int fresh=0,late=0,hud=0,enabled=0,clean=0,burst_pace=0;
    int64_t x=0,y=0;
    float sx=0,sy=0,raw_x=0,raw_y=0,yaw=0,pitch=0,step_x=0,step_y=0;
    float left_x=0,left_y=0,adjust_x=0,adjust_y=0,fov=0;
    bool pixels=false;
    int subpixel=0, aim_clock=0;
    int64_t aim_time=0;
    float translation=0,orbit=0,mouse_hz=0;
    float cp_warp_scale=1.f;
    int cp_hud_suppressed=0,cp_hud_only=0;
    camera::Pose pose{};
    UINT last=0;
    HRESULT count_hr=E_PENDING,stats_hr=E_PENDING;
    DXGI_FRAME_STATISTICS stats{};
};
struct PresentTrace {
    std::vector<PresentRow> rows;
    static constexpr unsigned max_rows=24576;
    static constexpr int64_t max_seconds=60;
    static constexpr bool visual=false, gpuTiming=true;
    std::vector<unsigned char> strips;
    int64_t start=0,x0=0,y0=0;
    unsigned n=0;
    reshade::api::swapchain* chain=nullptr;
    PresentRow* row=nullptr;
    void save() {
        fw_live::brake_trace.stop();
        fw_capture::messages.stop();
        SYSTEMTIME tm{};
        GetLocalTime(&tm);
        wchar_t name[100];
        swprintf_s(name,L"FrameWarp-%04u%02u%02u-%02u%02u%02u-%03u.csv",
            unsigned(tm.wYear),unsigned(tm.wMonth),unsigned(tm.wDay),unsigned(tm.wHour),
            unsigned(tm.wMinute),unsigned(tm.wSecond),unsigned(tm.wMilliseconds));
        const auto path=module_folder(self_module())+name;
        FILE* file=_wfopen(path.c_str(),L"wbx");
        bool ok=false;
        if(file) {
            std::fputs("frame,entry_ms,sample_ms,submit_ms,finish_ms,marker_ms,fg,indexed,sl_index,slot,size,reported,generated,buffer,match,timed,warped,route,fresh,late_latch,hud,fresh_enabled,clean_mode,burst_pace,mouse_x,mouse_y,yaw_per_count,pitch_per_count,raw_yaw,raw_pitch,warp_yaw,warp_pitch,step_yaw,step_pitch,left_yaw,left_pitch,adjust_yaw,adjust_pitch,vfov,pose_ok,fwd_x,fwd_y,fwd_z,right_x,right_y,right_z,base_pitch,count_hr,last_present_id,stats_hr,displayed_id,present_refresh,sync_refresh,sync_ms,subpixel,translation,orbit,aim_clock,aim_ms,mouse_hz,before_green,after_green,wm_active,wm_stage,wm_flags,wm_source,wm_regions,wm_boxes,wm_available,cp_warp_scale,cp_hud_suppressed,cp_hud_only,"
                "wm_result,wm_token,color_token,mask_token,wm_retained_boxes,wm_list,hud_serial,hud_previous,hud_epoch,hud_ready,hud_exact,hud_hold,hud_misses,hud_composed,hud_fallback,"
                "aim_source,packet_ms,pace_wait_ms,deadline_ms,pace_overrun_ms,flush_ms,slot_wait_ms,gpu_common_ms,gpu_compose_ms,gpu_warp_blit_ms,wm_owner_changed,cp_menu_passthrough,pitch_delayed,direct_rotation,mfg_group,mfg_source,mfg_original,delay_learned,delay_applied,profile_id,engine_commit,p6_v1\n",file);
            const auto time=[&](int64_t tick){return tick?qpc_ms(tick-start):-99999.;};
            for(unsigned i=0;i<n;++i) {
                const auto& r=rows[i];
                std::fprintf(file,"%llu,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%u,%u,%u,%d,%d,%u",
                    (unsigned long long)r.frame,time(r.entry),time(r.sample),time(r.submit),time(r.finish),time(r.marker),
                    r.fg,r.indexed,r.index,r.place,r.size,r.reported,r.generated,r.buffer);
                std::fprintf(file,",%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%lld,%lld",
                    r.matched,r.timed,r.warped,r.route,r.fresh,r.late,r.hud,r.enabled,r.clean,r.burst_pace,
                    (long long)(r.x-x0),(long long)(r.y-y0));
                std::fprintf(file,",%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g",
                    r.sx,r.sy,r.raw_x,r.raw_y,r.yaw,r.pitch,r.step_x,r.step_y,r.left_x,r.left_y,r.adjust_x,r.adjust_y,r.fov);
                const auto& p=r.pose;
                std::fprintf(file,",%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%ld,%u,%ld,%u,%u,%u,%.6f",
                    int(p.ok),p.fwd[0],p.fwd[1],p.fwd[2],p.right[0],p.right[1],p.right[2],p.pitch,
                    long(r.count_hr),r.last,long(r.stats_hr),r.stats.PresentCount,r.stats.PresentRefreshCount,
                    r.stats.SyncRefreshCount,time(r.stats.SyncQPCTime.QuadPart));
                std::fprintf(file,",%d,%.9g,%.9g,%d,%.6f,%.1f",r.subpixel,r.translation,r.orbit,r.aim_clock,time(r.aim_time),r.mouse_hz);
                for (unsigned pass=0;pass<2;++pass) {
                    std::fputc(',',file);
                    if (visual && r.pixels) {
                        const char hex[]="0123456789abcdef";
                        const auto* src=strips.data()+i*4096+pass*2048;
                        char encoded[4096];
                        for(unsigned k=0;k<2048;++k) {
                            encoded[k*2]=hex[src[k]>>4];encoded[k*2+1]=hex[src[k]&15];
                        }
                        std::fwrite(encoded,1,sizeof(encoded),file);
                    }
                }
                std::fprintf(file,",%u,%u,%u,%u,%u,%u,%u,%.4f,%d,%d",r.wmActive,r.wmStage,r.wmFlags,
                    r.wmSource,r.wmRegions,r.wmBoxes,r.wmAvailable,
                    r.cp_warp_scale,r.cp_hud_suppressed,r.cp_hud_only);
                std::fprintf(file,",%s,%u,%u,%u,%u,%d,%llu,%llu,%llu,%d,%d,%d,%u,%d,%d",
                    r.wmStage==6 && !r.wmFlags ? "cleared" : r.wmResult,
                    r.wmToken,r.colorToken,r.maskToken,r.retainedBoxes,int(r.markerList),
                    (unsigned long long)r.hudSerial,(unsigned long long)r.hudPrevious,(unsigned long long)r.hudEpoch,
                    int(r.hudReady),int(r.exact),int(r.held),r.hudMisses,int(r.composed),int(r.hudFallback));
                std::fprintf(file,",%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%d,%d",
                    r.aimSource,time(r.packet),r.paceStart?qpc_ms(r.flushStart-r.paceStart):0.,
                    time(r.deadline),r.overrun,
                    r.flushEnd?qpc_ms(r.flushEnd-r.flushStart):-1.,
                    r.fenceStart?(r.fenceEnd?qpc_ms(r.fenceEnd-r.fenceStart):-1.):0.,
                    r.gpu[0],r.gpu[1],r.gpu[2],int(r.wmOwnerChanged),int(r.cpMenu),int(r.pitchDelayed),r.directRotation);
                const auto& d=r.integration.output;
                std::fprintf(file,",%llu,%u,%u,%u,%u,%u,%s,%s\n",(unsigned long long)d.group,d.source,
                    d.original,d.learned,d.applied,r.integration.input.profile,r.engine_commit,fw_record::encode(r.integration).c_str());
            }
            ok=!std::ferror(file);
            ok=std::fclose(file)==0 && ok;
        }
        const auto logpath=path.substr(0,path.size()-4)+L".log";
        FILE* log_file=_wfopen(logpath.c_str(),L"wbx");
        bool wrote_log=fw_capture::messages.write(log_file,qpc_freq());
        if(log_file) {
            fw_live::brake_trace.write(log_file);
            wrote_log=!std::ferror(log_file) && wrote_log;
            wrote_log=std::fclose(log_file)==0 && wrote_log;
        }
        trace_state.store(!ok ? 3 : wrote_log ? 2 : 9);
        start=0;chain=nullptr;n=0;
        std::vector<PresentRow>().swap(rows);
        std::vector<unsigned char>().swap(strips);
    }
    int64_t due=0;
    void begin(reshade::api::swapchain* sc,uint64_t frame,int64_t entry,bool foreground,int64_t x,int64_t y) {
        row=nullptr;
        const int request=trace_state.load();
        if(!start && request==8){
            if(!foreground || g_settings.present_mode){due=0;trace_state.store(0);return;}
            if(!due)due=entry+4*qpc_freq();
            if(entry<due)return;
            due=0;
            start=entry;chain=sc;x0=x;y0=y;n=0;
            rows.clear();
            rows.reserve(max_rows);
            fw_capture::messages.begin(entry);
            fw_live::brake_trace.begin(fw_capture::messages.session.load());
            trace_state.store(1);
        }
        if(start && (request==7 || entry-start>=max_seconds*qpc_freq() || n>=max_rows || !foreground || g_settings.present_mode)) {
            save();
            return;
        }
        if(!start || chain!=sc)return;
        rows.push_back({});
        row=&rows.back();
        ++n;
        auto& r=*row;
        r.entry=entry;r.frame=frame;r.x=x;r.y=y;
        r.fg=g_fg.on;r.indexed=g_fg.by_index;r.index=g_fg.index;
        if(g_fg.on && g_fg.by_index) {
            r.place=g_fg.cadence.place;r.size=g_fg.cadence.size;r.reported=g_fg.cadence.reported;
            if(r.size>=2 && r.place<r.size)r.generated=int(g_fg.cadence.generated());
        }
        r.buffer=sc->get_current_back_buffer_index();
        r.enabled=g_settings.fg_fresh_mouse;r.clean=g_settings.clean_warp;
        r.burst_pace=g_settings.fg_burst_pace;
        r.aim_clock=g_settings.fg_aim_clock;
        r.mouse_hz=static_cast<float>(g_input.measured_hz());
    }
    void finish(reshade::api::swapchain* sc) {
        if(!row || sc!=chain)return;
        auto& r=*row;row=nullptr;
        r.finish=qpc_now();
        auto* native=reinterpret_cast<IDXGISwapChain*>(sc->get_native());
        if (!native)return;
        r.count_hr=native->GetLastPresentCount(&r.last);
        r.stats_hr=native->GetFrameStatistics(&r.stats);
    }
};
static PresentTrace present_trace;

// Called after the normal slot fence. Never wait for the last samples at save.
// IDs are one-based and scoped to the recording, just like pixel strips.
static bool trace_gpu_begin(TraceGpu& g,ID3D12CommandQueue* queue,ID3D12GraphicsCommandList* list) {
    auto& t=present_trace;
    if(g.id && g.start==t.start && g.id<t.n) {
        void* data=nullptr;
        D3D12_RANGE read{0,32};
        if(SUCCEEDED(g.times->Map(0,&read,&data))) {
            const auto* ticks=static_cast<const UINT64*>(data);
            for(unsigned k=0;k<3;++k)
                if(ticks[k+1]>=ticks[k])
                    t.rows[g.id-1].gpu[k]=1000.*double(ticks[k+1]-ticks[k])/g.frequency;
            D3D12_RANGE none{0,0};
            g.times->Unmap(0,&none);
        }
    }
    g.id=0;
    if(!queue || FAILED(queue->GetTimestampFrequency(&g.frequency)) || !g.frequency)return false;
    if(!g.heap) {
        D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,4,0};
        if(FAILED(g_dev.dev->CreateQueryHeap(&desc,IID_PPV_ARGS(&g.heap))))return false;
    }
    if(!g.times)g.times=make_buffer(32,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,
                                  D3D12_RESOURCE_STATE_COPY_DEST,L"Frame Warp diagnostic timings");
    if(!g.times)return false;
    list->EndQuery(g.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
    return true;
}
// Small scene patch a little above the crosshair. Each slot is reused only
// after begin_frame has observed its GPU fence. No wait or Map at submission.
static void trace_read_strip(Slot& s) {
    auto& t=present_trace;
    const auto id=s.strip_id;
    s.strip_id=0;
    if (!id || !s.strip || !t.start || s.strip_start!=t.start || id>t.n || !t.visual) return;
    void* data=nullptr;
    D3D12_RANGE read{0,32768};
    if (FAILED(s.strip->Map(0,&read,&data)))return;
    auto* out=t.strips.data()+(id-1)*4096;
    for (unsigned line=0;line<32;++line) {
        const auto* src=static_cast<const unsigned char*>(data)+1024*line;
        for (unsigned x=0;x<128;++x) {
            unsigned g;
            if (s.strip_format==DXGI_FORMAT_R10G10B10A2_UNORM) {
                unsigned packed;
                std::memcpy(&packed,src+4*x,4);
                g=(packed>>12)&255;
            } else if (s.strip_format==DXGI_FORMAT_R16G16B16A16_FLOAT) {
                unsigned short half;
                std::memcpy(&half,src+8*x+2,2);
                g=(half&0x8000)?0:std::min(255u,unsigned(half)>>7);
            } else g=src[4*x+1];
            *out++=static_cast<unsigned char>(g);
        }
    }
    D3D12_RANGE none{0,0};
    s.strip->Unmap(0,&none);
    t.rows[id-1].pixels=true;
}
static bool trace_record_strip(Slot& s,ID3D12GraphicsCommandList* l,ID3D12Resource* before,ID3D12Resource* after) {
    const auto d=after->GetDesc();
    const auto fmt=d.Format;
    if (d.Width<128 || d.Height<64 || d.SampleDesc.Count!=1 ||
        !(fmt==DXGI_FORMAT_R10G10B10A2_UNORM || fmt==DXGI_FORMAT_R16G16B16A16_FLOAT ||
          fmt==DXGI_FORMAT_R8G8B8A8_UNORM || fmt==DXGI_FORMAT_B8G8R8A8_UNORM)) return false;
    if (!s.strip) s.strip=make_buffer(32768,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,
        D3D12_RESOURCE_STATE_COPY_DEST,L"Frame Warp diagnostic strip");
    if (!s.strip) return false;
    const UINT left=UINT(d.Width/2)-64,top=d.Height*2/5-8;
    const D3D12_BOX box{left,top,0,left+128,top+16,1};
    for (UINT pass=0;pass<2;++pass) {
        D3D12_TEXTURE_COPY_LOCATION dst{},src{};
        dst.pResource=s.strip.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset=pass*16384;
        dst.PlacedFootprint.Footprint={fmt,128,16,1,1024};
        src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.pResource=pass?after:before;
        const auto state=pass?D3D12_RESOURCE_STATE_RENDER_TARGET:kNpsr;
        barrier(l,src.pResource,state,D3D12_RESOURCE_STATE_COPY_SOURCE);
        l->CopyTextureRegion(&dst,0,0,0,&src,&box);
        barrier(l,src.pResource,D3D12_RESOURCE_STATE_COPY_SOURCE,state);
    }
    s.strip_format=fmt;
    return true;
}
