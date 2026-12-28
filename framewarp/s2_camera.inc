// Inside hooks.cpp, after MinHook initialization. Only a local opt-in test changes returned yaw.
namespace camera_probe {
using GetView = void (*)(void*,float,void*);
GetView original=nullptr;
bool return_yaw(void* out,double yaw) {
    __try {
        std::memcpy(static_cast<unsigned char*>(out)+offsetof(s2cam::View,yaw),&yaw,sizeof(yaw));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void observe(void* component,float dt,void* out) {
    original(component,dt,out);
    if (!s2cam::armed.load(std::memory_order_relaxed)) return;
    ++s2cam::calls;
    const auto epoch=s2diag::rec.epoch.load();
    const auto test=s2cam::mode.load(std::memory_order_relaxed);
    if ((!epoch && !test) || !out) return;
    s2cam::Sample s{};
    s.time=qpc_now();
    if (!safe_read(out,&s.pose,52) || !s.pose.valid()) return;
    if (test) {
        std::lock_guard<std::mutex> guard(s2cam::test_mutex);
        if (s2cam::armed.load() && s2cam::mode.load()==test) {
            double yaw=0;
            auto& t=s2cam::trial;
            if (t.prepare(reinterpret_cast<uintptr_t>(component),s.pose,qpc_ms(s.time),test,yaw)) {
                t.wrote=return_yaw(out,yaw);
                if (t.wrote) ++s2cam::applied;
            }
            s2cam::locked.store(t.matches>=3);
        }
    }
    // Preserve original UE samples for comparison against the delivered view.
    if (!epoch) return;
    ++s2cam::valid;
    auto& r=s2diag::rec;
    std::lock_guard<std::mutex> guard(r.guard);
    if (r.epoch.load()!=epoch || !s2cam::armed.load()) return;
    if (r.views<128) r.native[r.views++]=s;
    else ++r.viewDrops;
}

// Check the Win64 this and DesiredView argument moves at instruction boundaries.
// No mid-function hook, fallback address or guess on a different build.
bool arguments(const unsigned char* entry,size_t bytes) {
    unsigned char buf[176]{};
    const size_t len=std::min<size_t>(bytes,144);
    if (!safe_read(entry,buf,len)) return false;
    bool self=false, output=false;
    for (size_t i=0;i<len;) {
        hde64s h{};
        auto p=buf+i;
        const unsigned n=hde64_disasm(p,&h);
        if (!n || (h.flags&F_ERROR) || i+n>len || h.opcode==0xc3 || h.opcode==0xe9 ||
            h.opcode==0xeb || h.opcode==0xe8 || h.opcode==0xff) return false;
        if (n==3) {
            self |= (p[0]==0x48 && ((p[1]==0x8b && p[2]==0xf1) || (p[1]==0x89 && p[2]==0xce)));
            output |= (p[0]==0x49 && p[1]==0x8b && p[2]==0xd8) ||
                      (p[0]==0x4c && p[1]==0x89 && p[2]==0xc3);
        }
        if (self && output) return true;
        i+=n;
    }
    return false;
}

unsigned locate() {
    using namespace s2cam;
    auto base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    if (!base || !g_mh_ready) return Failed;
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!safe_read(base,&dos,sizeof(dos)) || dos.e_magic!=IMAGE_DOS_SIGNATURE ||
        dos.e_lfanew<=0 || dos.e_lfanew>0x100000 ||
        !safe_read(base+dos.e_lfanew,&nt,sizeof(nt)) || nt.Signature!=IMAGE_NT_SIGNATURE ||
        nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 || nt.FileHeader.NumberOfSections>96) return Unsupported;
    auto table=base+dos.e_lfanew+offsetof(IMAGE_NT_HEADERS64,OptionalHeader)+nt.FileHeader.SizeOfOptionalHeader;
    const auto size=nt.OptionalHeader.SizeOfImage;
    logf(Log::info,"STALKER2 camera build %08X size %08X",unsigned(nt.FileHeader.TimeDateStamp),unsigned(size));
    unsigned char* hit=nullptr;
    unsigned char buf[16384+48];
    for (unsigned j=0;j<nt.FileHeader.NumberOfSections;++j) {
        IMAGE_SECTION_HEADER sec{};
        if (!safe_read(table+j*sizeof(sec),&sec,sizeof(sec))) return Unsupported;
        if (std::memcmp(sec.Name,".text\0",6) || !(sec.Characteristics&IMAGE_SCN_MEM_EXECUTE)) continue;
        const size_t length=sec.Misc.VirtualSize;
        if (sec.VirtualAddress>=size || length>size-sec.VirtualAddress) return Unsupported;
        auto start=base+sec.VirtualAddress;
        for (size_t off=0;off+48<=length;off+=16384) {
            const size_t n=std::min<size_t>(length-off,sizeof(buf));
            if (!safe_read(start+off,buf,n)) return Unsupported;
            for (size_t i=0;i<16384 && i+48<=n;++i) {
                if (buf[i]!=0xf6 || !writer(buf+i)) continue;
                if (hit) return Ambiguous;
                hit=start+off+i;
            }
        }
    }
    if (!hit) return Absent;
    DWORD64 image=0;
    const auto f=RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(hit),&image,nullptr);
    if (!f || image!=reinterpret_cast<DWORD64>(base) || f->EndAddress>size ||
        f->BeginAddress>=f->EndAddress || hit<base+f->BeginAddress ||
        hit+48>base+f->EndAddress || f->EndAddress-f->BeginAddress>0x4000) return Unsupported;
    auto target=base+f->BeginAddress;
    if (!arguments(target,size_t(hit-target))) return Unsupported;
    if (MH_CreateHook(target,reinterpret_cast<void*>(&observe),reinterpret_cast<void**>(&original))!=MH_OK)
        return Failed;
    if (MH_EnableHook(target)!=MH_OK) { MH_RemoveHook(target); return Failed; }
    return Listening;
}
void poll_camera() {
    if (!s2cam::armed.load() || s2cam::state.load()!=s2cam::Idle) return;
    static std::once_flag once;
    std::call_once(once,[] {
        const auto result=locate();
        s2cam::state.store(result);
        logf(Log::info,"STALKER2 camera discovery: %s",s2cam::status[result]);
    });
}
}
