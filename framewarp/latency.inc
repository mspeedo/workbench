// The same present thread that submits the warp receives finish_present.
// Never wait for a future refresh. Resolve delayed results by exact DXGI ID.
struct TurnMeter {
    latency::Window window;
    reshade::api::swapchain* chain=nullptr;
    int64_t end=0,submitted=0,updated=0;
    int mode=0;
    bool pending=false;
    void begin(reshade::api::swapchain* sc,bool foreground){
        const int next=foreground && g_fg.on && !g_settings.present_mode &&
            g_settings.enabled && g_settings.fg_fresh_mouse &&
            (latency::show.load() || present_trace.row)
            ? (g_settings.fg_aim_clock?1+g_settings.fg_smoothing_ms:1):0;
        if(!next && !mode)return;
        if(pending || mode!=next || chain!=sc){
            window.reset();updated=0;
            latency::lastUpdate=0;
        }
        chain=sc;mode=next;pending=next!=0;end=submitted=0;
    }
    void finish(reshade::api::swapchain* sc,PresentRow* row,int64_t now){
        if(!pending || sc!=chain)return;
        pending=false;
        const auto hz=qpc_freq();
        const int64_t start=window.advance(end,now,hz);
        latency::Sample s{};
        if(start && end>start && submitted>=end && submitted<=now){
            latency::Reports reports;
            camera::movement_reports(start,end,reports);
            s.input=reports.mean();s.count=reports.n;
        }
        s.submit=submitted;s.finish=now;
        if(row){
            s.trace=present_trace.start;s.row=present_trace.n;s.frame=row->frame;
            row->turnCount=s.count;
            if(s.count)row->turnPresent=qpc_ms(now-s.input);
        }
        UINT id=0;DXGI_FRAME_STATISTICS stats{};
        bool haveId=false,haveStats=false;
        if(row){
            id=row->last;stats=row->stats;
            haveId=row->count_hr==S_OK;haveStats=row->stats_hr==S_OK;
        }else if(auto* dx=reinterpret_cast<IDXGISwapChain*>(sc->get_native())){
            haveId=dx->GetLastPresentCount(&id)==S_OK;
            haveStats=dx->GetFrameStatistics(&stats)==S_OK;
        }
        window.push(s,haveId,id);
        if(haveStats && stats.PresentRefreshCount==stats.SyncRefreshCount && stats.SyncQPCTime.QuadPart>0){
            if(auto* m=window.match(stats.PresentCount,stats.SyncQPCTime.QuadPart,now,hz)){
                if(m->row && m->trace==present_trace.start && m->row<=present_trace.rows.size()){
                    auto& r=present_trace.rows[m->row-1];
                    if(m->frame==r.frame)r.turnRefresh=qpc_ms(m->refresh-m->input);
                }
            }
        }
        if(latency::show.load() && now-updated>=hz/5){
            updated=now;
            const auto a=window.summarize(now,hz);
            latency::presentUs=a.frames>=5?int(a.present*1000/a.packets+.5):-1;
            latency::refreshUs=a.matches>=5?int(a.display*1000/a.shown+.5):-1;
            latency::frames=a.frames;latency::matches=a.matches;
            latency::lastUpdate=now;
        }
    }
};
static TurnMeter turnMeter;
