// Included in warp.cpp inside r2w. The timer never runs from Present.
extern "C" void SourceCapSnapshot(unsigned*,unsigned*);
namespace sourcepace {
bool detected() {
    static const bool match=[] {
        wchar_t image[32768];
        const DWORD size=GetModuleFileNameW(nullptr,image,32768);
        if (!size || size>=32768) return false;
        const auto slash=std::wcsrchr(image,L'\\');
        const auto name=slash ? slash+1 : image;
        return !_wcsicmp(name,L"Stalker2-Win64-Shipping.exe") ||
               !_wcsicmp(name,L"Stalker2-WinGDK-Shipping.exe");
    }();
    return match;
}
struct Row {
    const char* type;
    uint32_t id;
    int64_t stamp;
    double waited;
    int fps;
    float x=0,y=0,z=0,yaw=0,pitch=0;
    int slot=-1,size=0,reported=0,warp=0;
    unsigned output=0,limit=0;
    HRESULT result=E_PENDING;
    DXGI_FRAME_STATISTICS stats{};
};
static std::mutex guard;
static std::vector<Row> rows;
static int64_t start=0;
void event(const char* type,uint32_t token,int64_t when,double wait,const float* forward,float yaw,float pitch) {
    if (!recording.load(std::memory_order_relaxed)) return;
    Row row{type,token,when,wait,target.load()};
    row.yaw=yaw; row.pitch=pitch;
    if (forward) { row.x=forward[0]; row.y=forward[1]; row.z=forward[2]; }
    std::lock_guard<std::mutex> lock(guard);
    if (recording.load() && when>=start && rows.size()<32768) rows.push_back(row);
}
struct Timer {
    HANDLE handle=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    ~Timer() { if (handle) CloseHandle(handle); }
    void until(int64_t deadline,int fps) {
        const double left=qpc_ms(deadline-qpc_now());
        if (left>.45) {
            LARGE_INTEGER interval;
            interval.QuadPart=-int64_t((left-.35)*10000.);
            if (handle && SetWaitableTimer(handle,&interval,0,nullptr,nullptr,FALSE))
                WaitForSingleObject(handle,DWORD(left)+2);
            else if (left>1.) Sleep(DWORD(left));
        }
        while (qpc_now()<deadline && target.load(std::memory_order_relaxed)==fps) YieldProcessor();
    }
};
void source(uint32_t token,bool native) {
    const int fps=target.load(std::memory_order_relaxed);
    if (!fps && !recording.load(std::memory_order_relaxed)) return;
    const int64_t now=qpc_now(),hz=qpc_freq();
    static std::atomic<int64_t> last_native{0};
    if (native) last_native.store(now);
    else if (now-last_native.load()<hz/2) return;
    if (!fps) { event(native?"sleep_return":"sim_fallback",token,now); return; }
    static std::atomic_flag busy=ATOMIC_FLAG_INIT;
    if (busy.test_and_set(std::memory_order_acquire)) return;
    static Clock clock;
    static Timer timer;
    const int mode=native?1:2;
    if (path.load()!=mode) clock={};
    const auto due=clock.due(token,fps,now,hz);
    if (due) {
        if (due>now) timer.until(due,fps);
        const auto end=qpc_now();
        const auto elapsed=end-clock.release;
        period_us.store(clock.release && elapsed<hz/4 ? int64_t(qpc_ms(elapsed)*1000.) : 0);
        const double waited=due>now?qpc_ms(end-now):0.;
        wait_us.store(int64_t(waited*1000.));
        clock.release=end;
        path.store(mode);
        last_tick.store(end);
        event(native?"sleep_return":"sim_fallback",token,end,waited);
    }
    busy.clear(std::memory_order_release);
}
static void save() {
    SYSTEMTIME t{}; GetLocalTime(&t);
    wchar_t file[100];
    swprintf_s(file,L"MFG-Pacing-%04u%02u%02u-%02u%02u%02u-%03u.csv",
        unsigned(t.wYear),unsigned(t.wMonth),unsigned(t.wDay),unsigned(t.wHour),
        unsigned(t.wMinute),unsigned(t.wSecond),unsigned(t.wMilliseconds));
    const auto name=module_folder(self_module())+file;
    FILE* out=nullptr;
    _wfopen_s(&out,name.c_str(),L"wbx");
    bool ok=false;
    if (out) {
        std::fputs("event,token,time_ms,source_limit_fps,added_wait_ms,fwd_x,fwd_y,fwd_z,slot,size,reported,framewarp,stats_hr,present_count,present_refresh,sync_refresh,sync_ms,output_cap_fps,reflex_limit_us,correction_yaw_rad,correction_pitch_rad\n",out);
        for (const auto& r:rows) {
            std::fprintf(out,"%s,%u,%.6f,%d,%.6f,%.9g,%.9g,%.9g,%d,%d,%d,%d,%ld,%u,%u,%u,%.6f,%u,%u,%.9g,%.9g\n",
                r.type,r.id,qpc_ms(r.stamp-start),r.fps,r.waited,r.x,r.y,r.z,r.slot,r.size,r.reported,r.warp,
                long(r.result),r.stats.PresentCount,r.stats.PresentRefreshCount,r.stats.SyncRefreshCount,
                SUCCEEDED(r.result)?qpc_ms(r.stats.SyncQPCTime.QuadPart-start):-1.,r.output,r.limit,r.yaw,r.pitch);
        }
        const bool clean=!std::ferror(out);
        ok=std::fclose(out)==0 && clean;
    }
    logf(Log::info,"MFG pacing: %s %s",ok?"saved":"write failed",utf8(name).c_str());
    state.store(ok?4:5);
}
void tick(reshade::api::swapchain* sc) {
    const auto status=state.load();
    if (status<1 || status>3) return;
    const auto now=qpc_now();
    if (status==1) {
        rows.clear(); rows.reserve(32768);
        start=now+4*qpc_freq(); state.store(2); return;
    }
    if (now<start) return;
    if (status==2) { state.store(3); recording.store(true); }
    Row row{"present",g_fg.by_index?g_fg.index:0,now,0,target.load()};
    row.warp=int(g_settings.enabled);
    if (g_fg.on && g_fg.by_index) {
        row.slot=int(g_fg.cadence.place); row.size=int(g_fg.cadence.size);
        row.reported=int(g_fg.cadence.reported);
    }
    auto* chain=reinterpret_cast<IDXGISwapChain*>(sc->get_native());
    if (chain) row.result=chain->GetFrameStatistics(&row.stats);
#ifdef R2W_HAS_MFG_OBJECT
    SourceCapSnapshot(&row.output,&row.limit);
#endif
    {
        std::lock_guard<std::mutex> lock(guard);
        if (rows.size()<32768) rows.push_back(row);
        if (now-start<20*qpc_freq() && rows.size()<32768) return;
        recording.store(false);
    }
    save();
}
}
extern "C" void SourceAfterReflex(uint32_t token) {
    sourcepace::source(token,true);
}
