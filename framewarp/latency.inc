// One set of independent report cursors per active chain and input mode.
struct TurnMeter {
    latency::Window window;
    reshade::api::swapchain* chain=nullptr;
    int64_t end=0,submitted=0,updated=0;
    uint64_t serial=0;
    int mode=0;
    bool pending=false,original=false,stamped=false;
    unsigned markerKind=0;
    void resolve(bool display,uint64_t key,int64_t time,int64_t now){
        auto* m=window.complete(display,key,time,now,qpc_freq());
        if(!m || !m->row || m->trace!=present_trace.start || m->row>present_trace.rows.size())return;
        auto& r=present_trace.rows[m->row-1];
        if(m->frame!=r.frame)return;
        if(display){r.turnRefresh=qpc_ms(m->refresh-m->displayInput);r.refreshReports=m->displayCount;}
        else{r.turnGpu=qpc_ms(m->gpu-m->gpuInput);r.gpuReports=m->gpuCount;}
    }
    void begin(reshade::api::swapchain* sc,bool foreground,ID3D12CommandQueue* queue){
        const bool active=foreground && !g_settings.present_mode && (latency::show.load() || present_trace.row);
        int next=0;
        if(active){
            if(!g_settings.enabled)next=g_fg.on?-1:-2;
            else if(g_fg.on && g_settings.fg_fresh_mouse)next=g_settings.fg_aim_clock?1+g_settings.fg_smoothing_ms:1;
        }
        if(!next && !mode)return;
        if(pending || mode!=next || chain!=sc){
            window.reset();updated=0;
            latency::lastUpdate=0;
        }
        chain=sc;mode=next;pending=next!=0;end=submitted=0;markerKind=0;stamped=false;original=false;
        if(!pending)return;
        ++serial;
        turnGpu.collect([&](uint64_t id,int64_t tick){resolve(false,id,tick,qpc_now());});
        if(mode<0){
            original=!g_fg.on || g_fg.cadence.original();
            if(original && g_fg.by_index){
                end=hooks::latency_packet(g_fg.index,markerKind);
                if(end>0){
                    OwnCommands own;
                    submitted=qpc_now();
                    turnGpu.off(queue,serial);
                }
            }
        }
    }
    void finish(reshade::api::swapchain* sc,PresentRow* row,int64_t now){
        if(!pending || sc!=chain)return;
        pending=false;
        const auto hz=qpc_freq();
        // Intermediate generated pictures in baseline mode never consume reports.
        const bool intermediate=mode<0 && !original;
        const int64_t start=intermediate?0:window.advance(end,now,hz);
        latency::Sample s{};
        s.serial=serial;s.eligible=end>0 && submitted>=end && submitted<=now;
        if(start && end>start && s.eligible){
            latency::Reports reports;
            camera::movement_reports(start,end,reports);
            s.input=reports.mean();s.count=reports.n;
        }
        s.submit=submitted;s.finish=now;
        if(row){
            s.trace=present_trace.start;s.row=present_trace.n;s.frame=row->frame;
            row->turnCount=s.count;
            row->turnSource=mode>0?(s.eligible?"fresh":"unavailable"):
                intermediate?"generated":!s.eligible?"unavailable":markerKind==2?"input_sample":"simulation_start";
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
        if(haveStats && stats.PresentRefreshCount==stats.SyncRefreshCount && stats.SyncQPCTime.QuadPart>0)
            resolve(true,stats.PresentCount,stats.SyncQPCTime.QuadPart,now);
        if(latency::show.load() && now-updated>=hz/5){
            updated=now;
            const auto a=window.summarize(now,hz);
            latency::presentUs=a.frames>=5?int(a.present*1000/a.packets+.5):-1;
            latency::refreshUs=a.matches>=5?int(a.display*1000/a.shown+.5):-1;
            latency::gpuUs=a.gpuFrames>=5?int(a.gpu*1000/a.gpuPackets+.5):-1;
            latency::frames=a.eligible;latency::matches=a.matches;latency::gpuFrames=a.gpuFrames;
            latency::baseline=mode<0;latency::lastUpdate=now;
        }
    }
};
static TurnMeter turnMeter;
