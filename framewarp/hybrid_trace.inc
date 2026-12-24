// The presenter owns all samples. Only requests/status cross threads.
// Reuse the presenter's timestamp queries after the slot fence completes.
static std::atomic<int> hybrid_state{0};
struct HybridTrace {
    struct Row {
        uint64_t source=0,repeat=0;
        unsigned token=0,place=0,size=0,queued=0;
        bool fresh=false,hud=false,valid=false;
        int64_t aim=0,submit=0,returned=0,due=0,sample=0,packet=0,marker=0,pose=0,dx=0,dy=0;
        float bx=0,by=0,yaw=0,pitch=0,fx=0,fy=0,fz=0,sx=0,sy=0;
        double wait=-1,work=-1;
    };
    std::vector<Row> rows;
    size_t pending[kPSlots]{};
    int64_t arm=0,start=0;
    void tick() {
        if(!start && hybrid_state.load(std::memory_order_relaxed)!=1)return;
        const int64_t now=qpc_now();
        if(g_settings.present_mode!=2) {finish();return;}
        if(!start) {
            if(!arm)arm=now+4*qpc_freq();
            if(now<arm)return;
            start=now;
            rows.reserve(12000);
            hybrid_state.store(2);
        } else if(now-start>=20*qpc_freq() || rows.size()>=12000)finish();
    }
    void gpu(int pi,int64_t submitted,double begin,double ms) {
        if(!start || !pending[pi])return;
        auto& r=rows[pending[pi]-1];
        pending[pi]=0;
        if(r.submit!=submitted)return;
        r.wait=std::max(0.,qpc_ms(int64_t(begin)-submitted));
        r.work=ms;
    }
    void record(int pi,uint64_t seq,uint64_t repeat,const Shown& s,const View& v,
                int64_t submit,int64_t returned,int64_t due,unsigned queued) {
        if(!start)return;
        rows.emplace_back();
        pending[pi]=rows.size();
        auto& r=rows.back();
        const auto& c=s.cam;
        r.source=seq;r.repeat=repeat;r.token=c.sourceToken;r.place=c.sourcePlace;r.size=c.sourceSize;
        r.queued=queued;r.hud=s.hud;r.fresh=v.fresh;r.valid=v.valid;
        r.submit=submit;r.returned=returned;r.due=due;r.marker=c.hybrid.marker;r.pose=c.base.t;
        if(v.fresh){r.sample=v.pan.time;r.packet=v.pan.marker;r.dx=v.pan.x;r.dy=v.pan.y;}
        r.aim=v.pan.aim_time;r.bx=v.pan.bias_x;r.by=v.pan.bias_y;
        r.yaw=v.yaw;r.pitch=v.pitch;
        r.fx=c.base.fwd[0];r.fy=c.base.fwd[1];r.fz=c.base.fwd[2];
        r.sx=c.yaw_per_count;r.sy=c.pitch_per_count;
    }
    void finish() {
        bool ok=false;
        if(!rows.empty()) {
            const auto path=module_folder(self_module())+L"Hybrid360-"+std::to_wstring(start)+L".csv";
            if(FILE* f=_wfopen(path.c_str(),L"wbx")) {
                std::fputs("source,repeat,sl_index,slot,size,queue_depth,hud,fresh,view_valid,submit_ms,return_ms,due_ms,sample_ms,packet_ms,marker_ms,pose_ms,mouse_dx,mouse_dy,yaw,pitch,fwd_x,fwd_y,fwd_z,yaw_per_count,pitch_per_count,gpu_wait_ms,gpu_work_ms,aim_ms,lead_yaw,lead_pitch\n",f);
                const auto t=[&](int64_t tick){return tick?qpc_ms(tick-start):-99999.;};
                for(const auto& r:rows) {
                    std::fprintf(f,"%llu,%llu,%u,%u,%u,%u,%d,%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%lld,%lld,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.6f,%.6f,%.6f,%.9g,%.9g\n",
                        (unsigned long long)r.source,(unsigned long long)r.repeat,r.token,r.place,r.size,r.queued,
                        int(r.hud),int(r.fresh),int(r.valid),t(r.submit),t(r.returned),t(r.due),t(r.sample),
                        t(r.packet),t(r.marker),t(r.pose),(long long)r.dx,(long long)r.dy,r.yaw,r.pitch,
                        r.fx,r.fy,r.fz,r.sx,r.sy,r.wait,r.work,t(r.aim),r.bx,r.by);
                }
                ok=!std::ferror(f);
                ok=std::fclose(f)==0 && ok;
            }
            logf(Log::info,"Hybrid 360: %u submissions, %s %s",unsigned(rows.size()),ok?"saved":"write failed",utf8(path).c_str());
        }
        rows.clear();
        for(auto& id:pending)id=0;
        start=arm=0;
        hybrid_state.store(ok?3:4);
    }
    ~HybridTrace(){if(start || arm)finish();}
};
