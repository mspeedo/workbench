// Native signatures, root selection and ink geometry layout adapted
// from dariulone/cyberpunk-vr-port, 6f55ff2. Use the 2.51 entry bytes from
// rust/crates/cvr-render/src/world_markers.rs. The legacy src/Hooks/WorldMarkers.cpp
// lists the same addresses but different prologues.
/*
MIT License

Copyright (c) 2026 dariulone

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
namespace marker {
using U = uint64_t;
std::atomic<int> state{0}; // 0 idle, 2 installed & active, 3 tripped (can re-arm via toggle), -1 install failed
std::atomic<bool> enabled{false};
std::atomic<unsigned> consecutiveFaults{0};
bool active() {
    return enabled.load(std::memory_order_relaxed) && state.load(std::memory_order_acquire)==2;
}
void onFault(const char* where) {
    const unsigned n=consecutiveFaults.fetch_add(1,std::memory_order_relaxed)+1;
    if(n==1 || n==64)
        logf(Log::warning,"CP world marker SEH fault in %s (consecutive=%u%s)",
             where,n,n>=64?", pausing until toggled":"");
    if(n>=64) state.store(3,std::memory_order_release);
}
template<class T> T read(const void* p,size_t offset) {
    T value;
    std::memcpy(&value,static_cast<const uint8_t*>(p)+offset,sizeof(T));
    return value;
}
constexpr U cname(const char* s) {
    U h=14695981039346656037ull;
    for(;*s;++s) h=(h^U(*s))*1099511628211ull;
    return h;
}
// ISerializable::GetType, CClass::parent and CClass::name from RED4ext.SDK.
// No retained engine pointers are dereferenced. Compare both weak identity words
// against the live object passed to Paint, including the reference control block.
struct Identity { void* widget; void* refs; };
struct Root { Identity id; U expires; MarkerCamera ui; };
Root roots[4096]{};
// Most paint calls belong to ordinary HUD widgets. Reject those without
// locking or copying the camera. The locked identity check remains authoritative.
std::atomic<void*> candidates[4096]{};
std::mutex rootLock;
size_t slot(void* w) { return ((uintptr_t(w)>>4)*0x9e3779b9u >> 20)&4095; }
void* typeOf(void* obj) {
    using Fn=void*(*)(void*);
    return read<Fn>(read<void*>(obj,0),8)(obj);
}
bool classify(void* c, Identity& id, bool& eligible) {
    __try {
        auto type=typeOf(c);
        for(int i=0;type && i<64;++i,type=read<void*>(type,0x10)) {
            const U name=read<U>(type,0x18);
            if(name==cname("gameuiBaseMinimapMappinController") ||
               name==cname("gameuiBaseWorldMapMappinController")) {
                consecutiveFaults.store(0,std::memory_order_relaxed);
                return false;
            }
            if(name!=cname("gameuiMappinBaseController")) continue;
            bool presentation=read<uint8_t>(c,0x190)!=0;
            id=read<Identity>(c,presentation?0x170:0x40);
            if(!id.widget || !id.refs) return false;
            using Clamped=bool(*)(void*);
            eligible=!read<Clamped>(read<void*>(c,0),0x158)(c);
            consecutiveFaults.store(0,std::memory_order_relaxed);
            return true;
        }
        consecutiveFaults.store(0,std::memory_order_relaxed);
    } __except(EXCEPTION_EXECUTE_HANDLER) { onFault("classify"); }
    return false;
}
// CP 2.51 UI view layout from cyberpunk-vr-port world_markers.rs and
// world_marker_math.rs. Snapshot during Update, never retain a game pointer.
MarkerCamera inkCamera(void* context) {
    MarkerCamera out{};
    if(!context) return out;
    __try {
        const auto exe=uintptr_t(GetModuleHandleW(nullptr));
        const auto view=read<void*>(context,0);
        if(!view || read<uintptr_t>(view,0)!=exe+0x46D82F8) return out;
        const auto system=read<void*>(view,8);
        if(!system || read<uintptr_t>(system,0)!=exe+0x47FCB18) return out;
        const auto c=static_cast<const uint8_t*>(system)+0x60;
        double q[4]{},length=0;
        for(unsigned i=0;i<4;++i) {
            q[i]=read<float>(c,0x10+4*i);
            length+=q[i]*q[i];
        }
        if(!(length>.99 && length<1.01)) return out;
        const auto p=c+0x190;
        float x=read<float>(p,0),y=read<float>(p,20);
        float ox=read<float>(p,32),oy=read<float>(p,36);
        if(!(x>.05f && x<100 && y>.05f && y<100 &&
             std::abs(ox)<.2f && std::abs(oy)<.2f &&
             std::abs(read<float>(p,44)-1)<1e-5f && read<float>(p,60)==0)) return out;
        const auto a=cp_math::axes_from_quat(q);
        const cp_math::Vec3 axes[]={a.right,a.up,a.fwd};
        for(int i=0;i<3;++i) {
            out.axis[i][0]=float(axes[i].x);
            out.axis[i][1]=float(axes[i].y);
            out.axis[i][2]=float(axes[i].z);
        }
        out.x=x;out.y=y;out.ox=ox;out.oy=oy;
        out.stamp=GetTickCount64();
    } __except(EXCEPTION_EXECUTE_HANDLER) { return MarkerCamera{}; }
    return out;
}
void collect(void* c,MarkerCamera ui={}) {
    if(!active() || !c) return;
    Identity id{}; bool eligible=false;
    if(!classify(c,id,eligible)) return;
    std::lock_guard<std::mutex> lock(rootLock);
    auto& r=roots[slot(id.widget)];
    if(!ui.stamp && id.widget==r.id.widget && id.refs==r.id.refs && GetTickCount64()-r.ui.stamp<30) ui=r.ui;
    r={id,eligible ? GetTickCount64()+350 : 0,ui};
    candidates[slot(id.widget)].store(eligible?id.widget:nullptr,std::memory_order_release);
}
bool hud(void* w, Identity id) {
    __try {
        auto self=read<Identity>(w,8);
        if(self.widget!=w || self.refs!=id.refs) return false;
        // The parent chain is live during recursive paint. Ignore other UI layers.
        for(int i=0;w && i<24;++i,w=read<void*>(w,0x168)) {
            auto proxy=read<void*>(w,0x148);
            auto layer=proxy?read<void*>(proxy,0x38):nullptr;
            if(layer) {
                auto type=typeOf(layer);
                consecutiveFaults.store(0,std::memory_order_relaxed);
                return type && read<U>(type,0x18)==cname("inkHUDLayer");
            }
        }
        consecutiveFaults.store(0,std::memory_order_relaxed);
    } __except(EXCEPTION_EXECUTE_HANDLER) { onFault("hud"); }
    return false;
}
void (*originalMappinUpdate)(void*,void*);
uintptr_t (*originalMappinPosition)(void*,void*);
void (*originalPaint)(void*,void*);
thread_local void* updating=nullptr;
thread_local bool owned=false;
thread_local MarkerCamera paintCamera;
// Streamline tokens associate ink geometry with the real HUD, including when
// the game has already started recording another frame before Present.
std::mutex regionLock;
MarkerList regionRing[8];
float canvasW=0,canvasH=0;
void canvas(void* context) {
    if(!context) return;
    float w=read<float>(context,80),h=read<float>(context,84);
    if(w>=640 && w<=16384 && h>=360 && h<=8640) {
        std::lock_guard<std::mutex> l(regionLock);
        canvasW=w; canvasH=h;
    }
}
void region(float x,float y,float right,float bottom,bool text,const MarkerCamera& ui) {
    if(!(std::isfinite(x) && std::isfinite(y) && std::isfinite(right) && std::isfinite(bottom))) return;
    uint32_t token=0;
    if(!camera::cp_frame(token)) return;
    std::lock_guard<std::mutex> l(regionLock);
    auto& a=regionRing[token%8];
    const uint64_t now=GetTickCount64();
    if(a.token!=token || !a.count) {
        a.token=token; a.count=0; a.ui={}; a.width=canvasW; a.height=canvasH;
    }
    a.stamp=now;
    if(ui.stamp>a.ui.stamp && now-ui.stamp<100) a.ui=ui;
    if(a.count<256) a.regions[a.count++]={x,y,right,bottom,text};
}
void MappinUpdate(void* c,void* context) {
    if(!active()) return originalMappinUpdate(c,context);
    canvas(context);
    const auto ui=inkCamera(context);
    auto saved=updating;
    updating=c;
    originalMappinUpdate(c,context);
    updating=saved;
    collect(c,ui); // clamp state is final after update
}
uintptr_t MappinPosition(void* c,void* pos) {
    auto result=originalMappinPosition(c,pos);
    if(c!=updating) collect(c);
    return result;
}
void Paint(void* w,void* ctx) {
    if(!active() || owned || !w) return originalPaint(w,ctx);
    if(candidates[slot(w)].load(std::memory_order_acquire)!=w) return originalPaint(w,ctx);
    Root r;
    { std::lock_guard<std::mutex> lock(rootLock); r=roots[slot(w)]; }
    if(r.id.widget!=w || r.expires<=GetTickCount64()) return originalPaint(w,ctx);
    if(!hud(w,r.id)) return originalPaint(w,ctx);
    paintCamera=r.ui;
    struct OwnedGuard { bool& f; ~OwnedGuard() { f=false; } } guard{owned};
    owned=true;
    originalPaint(w,ctx);
}

// Keep ownership by allocation index, since the pool can relocate before emission.
// A missing, old or oversized entry is always treated as ordinary UI.
struct Pool {
    void* owner;
    uintptr_t base;
    U stamp;
    size_t count;
    MarkerCamera ui;
    uint8_t flags[16384];
};
Pool pools[32]{};
std::mutex poolLock;
void* (*originalAllocate)(void*);
void* Allocate(void* batch) {
    void* result=originalAllocate(batch);
    if(!active() || !result || !batch) return result;
    auto owner=read<void*>(batch,0x28);
    if(!owner) return result;
    auto base=read<uintptr_t>(owner,0);
    auto delta=uintptr_t(result)-base;
    if(!base || delta%0x130) return result;
    auto index=delta/0x130;
    auto now=GetTickCount64();
    std::lock_guard<std::mutex> lock(poolLock);
    Pool* p=nullptr;
    for(auto& q:pools) {
        if(q.owner==owner) p=&q;
        else if(q.base==base) q.count=0;
    }
    if(!p) {
        p=&pools[0];
        for(auto& q:pools) if(q.stamp<p->stamp) p=&q;
        p->count=0;
    }
    if(now-p->stamp>350 || index==0) p->count=0;
    p->owner=owner; p->base=base; p->stamp=now;
    if(index>=sizeof(p->flags)) return result;
    if(!p->count) p->ui={};
    if(owned && paintCamera.stamp>p->ui.stamp) p->ui=paintCamera;
    if(index>p->count) std::memset(p->flags+p->count,0,index-p->count);
    p->flags[index]=owned;
    p->count=index+1;
    return result;
}
bool tagged(void* record,MarkerCamera& ui) {
    std::lock_guard<std::mutex> lock(poolLock);
    for(const auto& p:pools) {
        auto d=uintptr_t(record)-p.base;
        if(d<p.count*0x130 && d%0x130==0 && GetTickCount64()-p.stamp<350) {
            if(!p.flags[d/0x130]) return false;
            ui=p.ui;return true;
        }
    }
    return false;
}
struct Stream { void* geometry; uint8_t* vertices; uint32_t count; };
using Emit=void(*)(void*,void*,Stream*);
Emit originalQuad{},originalTriangles{};
void emit(Emit fn,void* ctx,void* record,Stream* stream) {
    MarkerCamera ui{};
    if(!active() || !stream || !tagged(record,ui)) return fn(ctx,record,stream);
    auto first=stream->count;
    fn(ctx,record,stream);
    if(!stream->vertices || stream->count<=first || stream->count-first>65536) return;
    {
        float x=1e8f,y=x,right=-x,bottom=-x;
        for(auto i=first;i<stream->count;++i) {
            const auto v=stream->vertices+size_t(i)*24;
            const auto vx=read<float>(v,0),vy=read<float>(v,4);
            x=std::min(x,vx); y=std::min(y,vy);
            right=std::max(right,vx); bottom=std::max(bottom,vy);
        }
        if(right>x && bottom>y) region(x,y,right,bottom,false,ui);
    }
}
void Quad(void* ctx,void* r,Stream* s) { emit(originalQuad,ctx,r,s); }
void Triangles(void* ctx,void* r,Stream* s) { emit(originalTriangles,ctx,r,s); }
void (*originalText)(void*,void*,void*);
void Text(void* r,void* ctx,void* data) {
    MarkerCamera ui{};
    if(active() && r && tagged(r,ui)) {
        float x=read<float>(r,0x10),y=read<float>(r,0x14);
        region(x,y,x,y,true,ui);
    }
    originalText(r,ctx,data);
}
bool install() {
    auto base=reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if(!base) return false;
    auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto pe=reinterpret_cast<IMAGE_NT_HEADERS*>(base+dos->e_lfanew);
    if(pe->FileHeader.TimeDateStamp!=0x6B0DCF48 || pe->OptionalHeader.SizeOfImage!=0x06BBF000)
        return false;
    struct Site { unsigned rva; const char* bytes; size_t length; void* hook; void** original; const char* label; };
#define SITE(fn) reinterpret_cast<void*>(&fn),reinterpret_cast<void**>(&original##fn),"CP2077 marker " #fn
    const Site sites[]={
        {0x309E590,"\x40\x55\x57\x41\x57\x48\x8d\xac\x24\x60\xfe\xff\xff\x48\x81\xec",16,SITE(MappinUpdate)},
        {0x309CCB0,"\x48\x89\x5c\x24\x10\x56\x48\x83\xec\x60\x80\xb9\xe3\x00\x00\x00",16,SITE(MappinPosition)},
        {0xB0A280,"\x40\x55\x53\x56\x41\x57\x48\x8d\x6c\x24\xa8\x48\x81\xec\x58\x01",16,SITE(Paint)},
        {0xA617C0,"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xec\x30\x48",16,SITE(Allocate)},
        {0xAF5F80,"\x48\x8b\xc4\x4c\x89\x40\x18\x55\x53\x56\x41\x56\x41\x57\x48\x8d",16,SITE(Quad)},
        {0xAF6A60,"\x48\x8b\xc4\x48\x89\x50\x10\x48\x89\x48\x08\x53\x55\x41\x55\x48",16,SITE(Triangles)},
        {0x3929050,"\x48\x8b\xc4\x4c\x89\x40\x18\x48\x89\x50\x10\x48\x89\x48\x08\x55",16,SITE(Text)},
    };
#undef SITE
    unsigned mismatches=0;
    for(const auto& s:sites) {
        const auto* entry=base+s.rva;
        if(!std::memcmp(entry,s.bytes,s.length)) continue;
        ++mismatches;
        const bool redirected=entry[0]==0xe9 && !std::memcmp(entry+5,s.bytes+5,s.length-5);
        size_t pos=0;
        while(pos<s.length && entry[pos]==static_cast<uint8_t>(s.bytes[pos])) ++pos;
        logf(Log::warning,"%s +0x%X %s (first difference at byte %u, expected %02X got %02X)",
             s.label,s.rva,redirected?"already redirected":"signature mismatch",
             unsigned(pos),unsigned(static_cast<uint8_t>(s.bytes[pos])),unsigned(entry[pos]));
    }
    if(mismatches) {
        logf(Log::warning,"CP world marker fix: %u of 7 sites mismatched. No marker hooks installed.",mismatches);
        return false;
    }
    for(auto& s:sites)
        if(!hooks::hook_function(base+s.rva,s.hook,s.original,s.label) || !*s.original) return false;
    return true;
}
void reset() {
    consecutiveFaults.store(0,std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(rootLock);
        std::memset(roots,0,sizeof(roots));
        for(auto& c:candidates) c.store(nullptr,std::memory_order_relaxed);
    }
    {
        std::lock_guard<std::mutex> lock(poolLock);
        for(auto& p:pools) { p.owner=nullptr; p.base=0; p.stamp=0; p.count=0; p.ui={}; }
    }
    {
        std::lock_guard<std::mutex> lock(regionLock);
        for(auto& a:regionRing) a=MarkerList{};
    }
    int expected=3;
    if(state.compare_exchange_strong(expected,2,std::memory_order_acq_rel))
        logf(Log::info,"CP world marker fix re-armed after toggle");
}
} // namespace marker
