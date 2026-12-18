// Recorded only on the game's present thread. Do not retain native objects.
// A missing finish event remains explicit rather than shifting later IDs.
struct PresentRow {
    uint64_t frame=0;
    int64_t entry=0,sample=0,submit=0,finish=0,marker=0;
    unsigned index=0,place=0,size=0,buffer=0;
    int fg=0,indexed=0,reported=0,generated=-1,matched=0,timed=0,warped=0,route=-1;
    int fresh=0,late=0,hud=0,enabled=0,clean=0,steady=0,fine=0,pacing=0,anchor=0;
    int64_t x=0,y=0;
    float sx=0,sy=0,raw_x=0,raw_y=0,yaw=0,pitch=0,step_x=0,step_y=0;
    float left_x=0,left_y=0,adjust_x=0,adjust_y=0,fov=0;
    camera::Pose pose{};
    UINT last=0;
    HRESULT count_hr=E_PENDING,stats_hr=E_PENDING;
    DXGI_FRAME_STATISTICS stats{};
};
struct PresentTrace {
    PresentRow rows[4096];
    int64_t start=0,x0=0,y0=0;
    unsigned n=0;
    reshade::api::swapchain* chain=nullptr;
    PresentRow* row=nullptr;
    void save() {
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
            std::fputs("frame,entry_ms,sample_ms,submit_ms,finish_ms,marker_ms,fg,indexed,sl_index,slot,size,reported,generated,buffer,match,timed,warped,route,fresh,late_latch,hud,fresh_enabled,clean_mode,steady,fine,pacing,anchor,mouse_x,mouse_y,yaw_per_count,pitch_per_count,raw_yaw,raw_pitch,warp_yaw,warp_pitch,step_yaw,step_pitch,left_yaw,left_pitch,adjust_yaw,adjust_pitch,vfov,pose_ok,fwd_x,fwd_y,fwd_z,right_x,right_y,right_z,base_pitch,count_hr,last_present_id,stats_hr,displayed_id,present_refresh,sync_refresh,sync_ms\n",file);
            const auto time=[&](int64_t tick){return tick?qpc_ms(tick-start):-99999.;};
            for(unsigned i=0;i<n;++i) {
                const auto& r=rows[i];
                std::fprintf(file,"%llu,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%u,%u,%u,%d,%d,%u",
                    (unsigned long long)r.frame,time(r.entry),time(r.sample),time(r.submit),time(r.finish),time(r.marker),
                    r.fg,r.indexed,r.index,r.place,r.size,r.reported,r.generated,r.buffer);
                std::fprintf(file,",%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%lld,%lld",
                    r.matched,r.timed,r.warped,r.route,r.fresh,r.late,r.hud,r.enabled,r.clean,r.steady,r.fine,
                    r.pacing,r.anchor,(long long)(r.x-x0),(long long)(r.y-y0));
                std::fprintf(file,",%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g",
                    r.sx,r.sy,r.raw_x,r.raw_y,r.yaw,r.pitch,r.step_x,r.step_y,r.left_x,r.left_y,r.adjust_x,r.adjust_y,r.fov);
                const auto& p=r.pose;
                std::fprintf(file,",%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%ld,%u,%ld,%u,%u,%u,%.6f\n",
                    int(p.ok),p.fwd[0],p.fwd[1],p.fwd[2],p.right[0],p.right[1],p.right[2],p.pitch,
                    long(r.count_hr),r.last,long(r.stats_hr),r.stats.PresentCount,r.stats.PresentRefreshCount,
                    r.stats.SyncRefreshCount,time(r.stats.SyncQPCTime.QuadPart));
            }
            ok=!std::ferror(file);
            ok=std::fclose(file)==0 && ok;
        }
        logf(Log::info,"Frame Warp trace: %u records, %s %s",n,ok?"saved":"write failed",utf8(path).c_str());
        trace_state.store(ok?2:3);
        start=0;chain=nullptr;n=0;
    }
    void begin(reshade::api::swapchain* sc,uint64_t frame,int64_t entry,bool foreground,int64_t x,int64_t y) {
        row=nullptr;
        static bool down=false;
        const bool hot=key_pressed(VK_F7,down) && (GetAsyncKeyState(VK_CONTROL)&0x8000);
        if(start && (entry-start>=5*qpc_freq() || n>=4096 || !foreground || g_settings.present_mode)) {
            save();
            return;
        }
        if(!start && foreground && !g_settings.present_mode && hot) {
            start=entry;chain=sc;x0=x;y0=y;n=0;
            trace_state.store(1);
        }
        if(!start || chain!=sc)return;
        row=&rows[n++];
        auto& r=*row;
        r={};r.entry=entry;r.frame=frame;r.x=x;r.y=y;
        r.fg=g_fg.on;r.indexed=g_fg.by_index;r.index=g_fg.index;
        if(g_fg.on && g_fg.by_index) {
            r.place=g_fg.cadence.place;r.size=g_fg.cadence.size;r.reported=g_fg.cadence.reported;
            if(r.size>=2 && r.place<r.size)r.generated=int(g_fg.cadence.generated());
        }
        r.buffer=sc->get_current_back_buffer_index();
        r.enabled=g_settings.fg_fresh_mouse;r.clean=g_settings.clean_warp;
        r.steady=g_settings.fg_steady_pan;r.fine=g_settings.fg_fine_aim;
        r.pacing=g_settings.fg_pan_pacing;r.anchor=g_settings.fg_anchor;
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
