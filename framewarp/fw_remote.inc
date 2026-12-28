namespace remote {
std::mutex lifecycle;
HANDLE map_handle=nullptr, child=nullptr;
char id[33]{}, message[192]{};
LONG pending=0;
uint64_t end_frame=0;
int64_t last_info=0;

void close_link() {
    s2diag::rec.cancel();
    active=false;
    AcquireSRWLockExclusive(&lock);
    if (bus) {
        InterlockedExchange(&bus->live,0);
        UnmapViewOfFile(bus);
        bus=nullptr;
    }
    if (map_handle) CloseHandle(map_handle);
    if (child) CloseHandle(child);
    map_handle=child=nullptr;
    duration=frames=scope=format=0;
    pending=0;
    ReleaseSRWLockExclusive(&lock);
}
void open_link() {
    if (active) return;
    const auto dir=module_folder(self_module());
    const auto exe=dir+L"FrameWarpBridge.exe";
    if (dir.empty() || GetFileAttributesW(exe.c_str())==INVALID_FILE_ATTRIBUTES) {
        std::snprintf(message,sizeof(message),"Place FrameWarpBridge.exe beside the add-on.");
        return;
    }
    GUID guid{};
    if (FAILED(CoCreateGuid(&guid))) return;
    wchar_t tag[64]{};
    for (unsigned i=0;i<16;++i)
        std::snprintf(id+2*i,3,"%02x",unsigned(reinterpret_cast<unsigned char*>(&guid)[i]));
    swprintf_s(tag,L"Local\\FrameWarp_%hs",id);
    map_handle=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Channel),tag);
    if (map_handle && GetLastError()!=ERROR_ALREADY_EXISTS)
        bus=static_cast<Channel*>(MapViewOfFile(map_handle,FILE_MAP_ALL_ACCESS,0,0,sizeof(Channel)));
    if (!bus) { close_link(); std::snprintf(message,sizeof(message),"Could not create the diagnostic channel."); return; }
    wchar_t game[1024]{};
    if (GetModuleFileNameW(nullptr,game,1024)<1024) {
        const auto* slash=std::wcsrchr(game,L'\\');
        WideCharToMultiByte(CP_UTF8,0,slash?slash+1:game,-1,bus->game,sizeof(bus->game),nullptr,nullptr);
    }
    bus->live=1;
    auto args=L"\""+exe+L"\" --session "+std::wstring(id,id+32)+L" --pid "+std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{};si.cb=sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,dir.c_str(),&si,&pi)) {
        const auto err=GetLastError();
        close_link();std::snprintf(message,sizeof(message),"FrameWarpBridge.exe launch error %lu",err);
        return;
    }
    CloseHandle(pi.hThread);
    child=pi.hProcess;
    message[0]=0;last_info=0;active=true;
}
void panel() {
    std::lock_guard<std::mutex> guard(lifecycle);
    if (!active) {
        if (ImGui::Button("Start remote diagnostics")) open_link();
        ImGui::SetItemTooltip("Private X36 mailbox. Shares game name, FrameWarp timing, camera, mouse deltas, rendering metadata and add-on logs. Stop here or exit the game.");
        if (*message) ImGui::TextWrapped("%s",message);
        return;
    }
    const LONG state=bus->status;
    const char* labels[]={"Connecting","Online","Collecting or uploading","Retrying GitHub","Check mailbox token","Closed"};
    ImGui::Text("Remote diagnostics | %s | %.8s",labels[state>=0 && state<=5?state:0],id);
    if (ImGui::Button("Stop remote diagnostics")) close_link();
}
// Finalize before acknowledging so the helper only reads a complete capture.
// All writers recheck the epoch under the recorder mutex.
void finish_discovery(Channel& out) {
    auto& r=s2diag::rec;
    r.cancel();
    AcquireSRWLockExclusive(&lock);
    auto emit=[&](const char* fmt,auto... args) {
        const unsigned n=unsigned(out.written)%lines;
        std::snprintf(out.log[n],stride,fmt,args...);
        InterlockedIncrement(&out.written);
    };
    for (unsigned i=0;i<r.samples;++i) {
        const auto& c=r.cams[i];
        const float* p=c.proj;
        emit("S2V camera %llu %.4f %u %u %.4f %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g"
             " %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g %.8g",
             static_cast<unsigned long long>(c.frame),qpc_ms(c.time-r.origin),c.token,c.flags,
             c.marker?qpc_ms(c.time-c.marker):-99999.0,c.fov,c.near_z,
             c.forward[0],c.forward[1],c.forward[2],c.pos[0],c.pos[1],c.pos[2],
             p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7],p[8],p[9],p[10],p[11],p[12],p[13],p[14],p[15]);
    }
    if (s2cam::armed.load()) {
        emit("S2V probe %u %u %u %u",s2cam::state.load(),s2cam::calls.load(),r.views,r.viewDrops);
        for (unsigned i=0;i<r.views;++i) {
            const auto& v=r.native[i];
            const auto& p=v.pose;
            emit("S2V ue %.4f %.10g %.10g %.10g %.9g %.9g %.9g %.8g",
                 qpc_ms(v.time-r.origin),p.xyz[0],p.xyz[1],p.xyz[2],p.pitch,p.yaw,p.roll,p.hfov);
        }
    }
    for (unsigned i=0;i<r.used;++i) {
        const auto& d=r.rows[i];
        const auto& k=d.key;
        emit("S2V draw %016llx %016llx %u %u %u %u %u %u %u %u %u %08x %.4f %.4f",
             static_cast<unsigned long long>(k.vs),static_cast<unsigned long long>(k.ps),
             k.count,k.instances,k.first,k.flags,k.rt.w,k.rt.h,k.rt.fmt,k.rt.colors,
             d.calls,d.seen,qpc_ms(d.first-r.origin),qpc_ms(d.last-r.origin));
    }
    emit("S2V end %llu %u %u %u %u %u",static_cast<unsigned long long>(r.start),r.span,r.samples,r.used,r.missed,r.overflow);
    ReleaseSRWLockExclusive(&lock);
}
void tick(bool foreground) {
    if (!active.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> guard(lifecycle);
    if (!active) return;
    if (WaitForSingleObject(child,0)==WAIT_OBJECT_0 || bus->status==5) {
        if (bus->status==4) std::snprintf(message,sizeof(message),"Mailbox access failed. Run FrameWarpBridge.exe locally to configure access.");
        else if (!bus->status) std::snprintf(message,sizeof(message),"Bridge failed to start. Run FrameWarpBridge.exe locally.");
        close_link();return;
    }
    auto& b=*bus;
    const auto now=qpc_now();
    if (!last_info || qpc_ms(now-last_info)>500) {
        last_info=now;
        const auto st=g_warp.status();
        b.width=LONG(st.width);b.height=LONG(st.height);
        b.flags=(g_settings.enabled?1:0)|(st.fg_on?2:0)|(st.warping?4:0)|
            (g_settings.use_depth?8:0)|(g_settings.hud_enable?16:0)|(g_settings.hud_streamline?32:0)|
            (g_settings.stalker2_enhancements?64:0)|(g_settings.present_mode?128:0);
        std::snprintf(b.info,sizeof(b.info),"%s",st.state);
    }
    b.presents=LONG(g_warp.present_count());
    b.trace=g_warp.capture_state();
    const LONG req=InterlockedCompareExchange(&b.request,0,0);
    if (!req || req==b.ack) return;
    const auto frame=g_warp.present_count();
    if (!pending) {
        pending=req;
        b.result=0;b.csv[0]=0;
        if (b.kind==7) {
            if (!stalker2::enabled()) b.result=4;
            else if (!foreground || g_settings.present_mode || b.trace==1 || b.trace>=4) b.result=2;
            else {
                const auto span=std::clamp(unsigned(b.span),1u,32u);
                s2diag::rec.begin(frame,span,now);
                end_frame=frame+span;
                return;
            }
        }
        const bool time=b.kind>=3 && b.kind<=5;
        const bool render=b.kind==2 || b.kind==5;
        if (time && (b.trace==1 || b.trace>=4 || g_settings.present_mode || !foreground)) b.result=2;
        else if (b.kind!=7) {
            if (render) {
                frames=std::clamp(unsigned(b.span),1u,32u);
                scope=b.scope==1?1u:0u;format=unsigned(b.format);
                hud::request_trace();
                end_frame=frame+frames.load()+2;
            }
            if (time) {
                duration=std::clamp(unsigned(b.seconds),1u,60u);
                g_warp.request_capture(b.kind==3?2:3);
                return;
            }
            if (render) return;
            b.result=1;
        }
    }
    if (b.kind==7 && !b.result) {
        if (!stalker2::enabled() || !foreground || g_settings.present_mode) {
            s2diag::rec.cancel();
            b.result=3;
        } else if (frame<end_frame) return;
        else finish_discovery(b);
    }
    if (frames && frame<end_frame) return;
    scope=0;frames=0;format=0;
    if (duration && !b.result) {
        if (b.trace==1 || b.trace>=4) return;
        b.result=3;
    }
    if (!b.result) b.result=1;
    duration=0;
    pending=0;
    InterlockedExchange(&b.ack,req);
}
} // namespace remote
