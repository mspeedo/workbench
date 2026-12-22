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
std::atomic<int> state{0}; // 0 idle, 2 installed & active, 3 cooldown, 4 safety stop, -1 install failed
std::atomic<bool> enabled{false};
std::mutex faultLock;
cp_tracking::FaultWindow faults;
cp_tracking::Recovery recovery;
bool active() {
    return enabled.load(std::memory_order_relaxed) && state.load(std::memory_order_acquire)==2;
}
void onFault(const char* where) {
    std::lock_guard<std::mutex> guard(faultLock);
    if(!active()) return;
    if(faults.record(GetTickCount64())) {
        const bool retry=recovery.trip(GetTickCount64());
        state.store(retry?3:4,std::memory_order_release);
        logf(Log::warning,"CP marker faults in %s: 64 in one second, %s",where,
             retry?"automatic retry pending":"safety stop until toggled");
    } else if(faults.count==1) {
        logf(Log::warning,"CP world marker SEH fault in %s",where);
    }
}
template<class T> T read(const void* p,size_t offset) {
    T value;
    std::memcpy(&value,static_cast<const uint8_t*>(p)+offset,sizeof(T));
    return value;
}
using cp_tracking::cname;
using cp_tracking::Kind;
// ISerializable::GetType, CClass::parent and CClass::name from RED4ext.SDK.
// No retained engine pointers are dereferenced. Compare both weak identity words
// against the live object passed to Paint, including the reference control block.
using cp_tracking::Identity;
using Registry=cp_tracking::Owners<MarkerCamera>;
Registry roots;
std::mutex rootLock;
std::atomic<unsigned> ownershipEpoch{};
void* typeOf(void* obj) {
    using Fn=void*(*)(void*);
    return read<Fn>(read<void*>(obj,0),abi::getType)(obj);
}
std::atomic<uint64_t> dumpUntilMs{0};
struct DumpKey { uint8_t tag; uint8_t flags; U name; U parent; };
std::mutex dumpLock;
DumpKey dumpSeen[128]{};
unsigned dumpSeenCount = 0;
__declspec(noinline) void noteClass(uint8_t tag, uint8_t flags, U name, U parent) {
    if (!name || GetTickCount64() >= dumpUntilMs.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lk(dumpLock);
    for (unsigned i = 0; i < dumpSeenCount; ++i) {
        if (dumpSeen[i].tag == tag && dumpSeen[i].flags == flags &&
            dumpSeen[i].name == name && dumpSeen[i].parent == parent) return;
    }
    if (dumpSeenCount >= 128) return;
    dumpSeen[dumpSeenCount++] = {tag, flags, name, parent};
    const char* kind = tag == 1 ? "Mappin" : tag == 2 ? "HUDLayerEntry" : tag == 3 ? "PaintLogic" : "Projection";
    logf(Log::info, "CP2077 marker class [%s] flags=0x%02X name=0x%016llX parent=0x%016llX",
         kind, unsigned(flags), (unsigned long long)name, (unsigned long long)parent);
}
void readClassHashes(void* obj, U& outName, U& outParent) {
    outName = outParent = 0;
    auto type = typeOf(obj);
    if (!type) return;
    outName = read<U>(type, abi::className);
    auto p = read<void*>(type, abi::classParent);
    if (p) outParent = read<U>(p, abi::className);
}
bool classify(void* c, Identity& id, bool& eligible) {
    __try {
        U leafName = 0, leafParent = 0;
        const bool dumping = GetTickCount64() < dumpUntilMs.load(std::memory_order_relaxed);
        if (dumping) readClassHashes(c, leafName, leafParent);
        auto type=typeOf(c);
        for(int i=0;type && i<64;++i,type=read<void*>(type,abi::classParent)) {
            const U name=read<U>(type,abi::className);
            if(name==cname("gameuiBaseMinimapMappinController") ||
               name==cname("gameuiBaseWorldMapMappinController")) {
                if (dumping) noteClass(1, 0x80, leafName, leafParent);
                return false;
            }
            if(name!=cname("gameuiMappinBaseController")) continue;
            bool presentation=read<uint8_t>(c,abi::presentation)!=0;
            id=read<Identity>(c,presentation?abi::cacheRoot:abi::widget);
            if(!id.widget || !id.refs) {
                if (dumping) noteClass(1, uint8_t(0x40 | (presentation ? 1 : 0)), leafName, leafParent);
                return true; // retire this controller only
            }
            using Clamped=bool(*)(void*);
            eligible=!read<Clamped>(read<void*>(c,0),abi::clamped)(c);
            if (dumping) noteClass(1, uint8_t((presentation ? 1 : 0) | (eligible ? 2 : 4)), leafName, leafParent);
            return true;
        }
        if (dumping) noteClass(1, 0x20, leafName, leafParent);
    } __except(EXCEPTION_EXECUTE_HANDLER) { onFault("classify"); }
    return false;
}
// CP 2.51 UI view layout from cyberpunk-vr-port world_markers.rs and
// world_marker_math.rs. Snapshot during Update, never retain a game pointer.
MarkerCamera inkCamera(void* context) {
    MarkerCamera out{};
    if(!context) return out;
    __try {
        const auto& image=engine_image();
        const auto exe=uintptr_t(image.base);
        const auto view=read<void*>(context,0);
        if(!view || read<uintptr_t>(view,0)!=exe+image.build->viewTable) return out;
        const auto system=read<void*>(view,abi::viewSystem);
        if(!system || read<uintptr_t>(system,0)!=exe+image.build->systemTable) return out;
        const auto c=static_cast<const uint8_t*>(system)+abi::uiCamera;
        double q[4]{},length=0;
        for(unsigned i=0;i<4;++i) {
            q[i]=read<float>(c,abi::uiRotation+4*i);
            length+=q[i]*q[i];
        }
        if(!(length>.99 && length<1.01)) return out;
        const auto p=c+abi::projection;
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
    } __except(EXCEPTION_EXECUTE_HANDLER) { onFault("inkCamera"); return MarkerCamera{}; }
    return out;
}
void collect(void* c,MarkerCamera ui={}) {
    if(!active() || !c) return;
    Identity id{}; bool eligible=false;
    if(!classify(c,id,eligible)) return;
    std::lock_guard<std::mutex> lock(rootLock);
    const auto previous=roots.epoch;
    roots.update(c,id,eligible,ui,GetTickCount64());
    if(previous!=roots.epoch)ownershipEpoch.store(roots.epoch,std::memory_order_relaxed);
}
void* hudLayer(void* w) {
    for(int i=0;w && i<24;++i,w=read<void*>(w,abi::parent)) {
        auto proxy=read<void*>(w,abi::proxy);
        auto layer=proxy?read<void*>(proxy,abi::proxyLayer):nullptr;
        if(layer) {
            auto type=typeOf(layer);
            return type && read<U>(type,abi::className)==cname("inkHUDLayer")?layer:nullptr;
        }
    }
    return nullptr;
}
bool hud(void* w, Identity id) {
    __try {
        auto self=read<Identity>(w,abi::self);
        return self.widget==w && self.refs==id.refs && hudLayer(w);
    } __except(EXCEPTION_EXECUTE_HANDLER) { onFault("hud"); }
    return false;
}
// CP 2.51 layouts from RED4ext.SDK (f9b8e14) and cyberpunk-vr-port
// hud_natives.rs. Take one nonblocking shared lock attempt. Never wait for
// spawning, and never dereference the projection's weak handle.
std::atomic<bool> extraFault{false};
Identity plateIn(void* layer) {
    Identity result{};
    auto lock=reinterpret_cast<volatile char*>(layer)+abi::layerLock;
    if(_InterlockedCompareExchange8(lock,1,0)!=0) return result;
    __try {
        auto entries=read<uint8_t*>(layer,abi::entries);
        auto n=read<uint32_t>(layer,abi::entryCount);
        if(entries && n<=512 && n<=read<uint32_t>(layer,abi::capacity)) {
            const bool dumping = GetTickCount64() < dumpUntilMs.load(std::memory_order_relaxed);
            for(unsigned i=0;i<n;++i) {
                auto controller=read<void*>(entries,i*abi::entryStride+abi::entryController);
                if(!controller) continue;
                auto type=typeOf(controller);
                if(dumping && type) {
                    U nm=0, pr=0;
                    readClassHashes(controller, nm, pr);
                    noteClass(2, 0, nm, pr);
                }
                if(!result.widget && type && cp_tracking::nameplate(read<U>(type,abi::className))) {
                    result=read<Identity>(controller,abi::plateWidget);
                    if(!dumping) break;
                }
            }
        }
    } __finally { _InterlockedExchangeAdd8(lock,-1); }
    return result;
}
// Stealth icons may be reparented under the projected nameplate widget.
// Cache only a weak identity, not a dereferenceable controller or HUD pointer.
Kind projectedLabel(void* w) {
    struct Cached {Identity id; U until;};
    static thread_local Cached cache[1024]{};
    static thread_local Identity plate{};
    static thread_local U refresh=0,expires=0;
    if(extraFault.load(std::memory_order_relaxed))return Kind::None;
    __try {
        const auto now=GetTickCount64();
        const bool dumping = now < dumpUntilMs.load(std::memory_order_relaxed);
        if(now>=refresh || dumping){
            refresh=now+16;
            auto layer=hudLayer(w);
            if(layer){
                auto id=plateIn(layer);
                if(id.widget && id.refs){plate=id;expires=now+350;}
                refresh=now+(id.widget?150:50);
            }
        }
        if(w==plate.widget && now<expires && hud(w,plate))return Kind::Plate;
        // Only inspect the live widget's strong primary controller. Cache
        // negative results briefly, never follow stored pointer values.
        const auto ctrl=read<Identity>(w,abi::logic);
        if(!ctrl.widget || !ctrl.refs)return Kind::None;
        auto& miss=cache[Registry::slot(ctrl.widget)&1023];
        if(!dumping && miss.id.same(ctrl) && now<miss.until)return Kind::None;
        auto type=typeOf(ctrl.widget);
        auto kind=type?cp_tracking::logicKind(read<U>(type,abi::className)):Kind::None;
        if(kind==Kind::None){
            if(dumping && type && hudLayer(w)) {
                U nm=0, pr=0;
                readClassHashes(ctrl.widget, nm, pr);
                noteClass(3, 0, nm, pr);
            }
            miss={ctrl,now+200};
            return Kind::None;
        }
        const auto bound=read<Identity>(ctrl.widget,abi::widget);
        if(bound.widget==w && bound.refs && hud(w,bound))return kind;
    } __except(EXCEPTION_EXECUTE_HANDLER) {
        if(!extraFault.exchange(true))logf(Log::warning,"CP projected labels disabled after layout fault");
    }
    return Kind::None;
}
void (*originalMappinUpdate)(void*,void*);
uintptr_t (*originalMappinPosition)(void*,void*);
void (*originalPaint)(void*,void*);
thread_local void* updating=nullptr;
thread_local Kind owned=Kind::None;
thread_local MarkerCamera paintCamera;
// Streamline tokens associate ink geometry with the real HUD, including when
// the game has already started recording another frame before Present.
std::mutex regionLock;
MarkerList regionRing[8];
cp_tracking::InkPair pairing;
uint64_t lastLookup=0;
// Publish width and height together. The canvas is shared by all mappins
// and normally changes only when the renderer changes resolution.
struct Canvas {float w,h;};
static_assert(std::atomic<Canvas>::is_always_lock_free);
std::atomic<Canvas> canvasSize{Canvas{}};
void canvas(void* context) {
    if(!context) return;
    float w=read<float>(context,abi::canvasWidth),h=read<float>(context,abi::canvasHeight);
    if(w>=640 && w<=16384 && h>=360 && h<=8640) {
        const auto last=canvasSize.load(std::memory_order_relaxed);
        if(w!=last.w || h!=last.h)canvasSize.store(Canvas{w,h},std::memory_order_relaxed);
    }
}
void region(float x,float y,float right,float bottom,bool text,const MarkerCamera& ui,Kind kind) {
    if(!(std::isfinite(x) && std::isfinite(y) && std::isfinite(right) && std::isfinite(bottom))) return;
    uint32_t token=0;
    if(!camera::cp_frame(token))return;
    std::lock_guard<std::mutex> l(regionLock);
    auto& a=regionRing[token%8];
    const uint64_t now=GetTickCount64();
    if(a.token!=token || !a.count || now-a.stamp>=100) {
        const auto dims=canvasSize.load(std::memory_order_relaxed);
        a.token=token; a.count=a.extras=0; a.ui={}; a.width=dims.w; a.height=dims.h;
    }
    a.stamp=now;
    if(ui.stamp>a.ui.stamp && now-ui.stamp<100) a.ui=ui;
    a.append(x,y,right,bottom,text,kind);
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
void (*originalProjection)(void*,void*,void*,float);
bool classifyProjection(void* proj, Identity& id) {
    __try {
        const auto owner=read<Identity>(proj,abi::projOwner);
        if(!owner.widget || !owner.refs) return false;
        const bool dumping = GetTickCount64() < dumpUntilMs.load(std::memory_order_relaxed);
        U nm=0, pr=0;
        if(dumping) readClassHashes(owner.widget, nm, pr);
        auto type=typeOf(owner.widget);
        bool isLogic=false;
        for(int i=0;type && i<64;++i,type=read<void*>(type,abi::classParent)) {
            if(read<U>(type,abi::className)==cname("inkIWidgetLogicController")) { isLogic=true; break; }
        }
        if(!isLogic) {
            if(dumping) noteClass(4, 0, nm, pr);
            return false;
        }
        id=read<Identity>(owner.widget,abi::widget);
        const bool ok = id.widget && id.refs;
        if(dumping) noteClass(4, uint8_t(1 | (ok ? 2 : 0)), nm, pr);
        return ok;
    } __except(EXCEPTION_EXECUTE_HANDLER) { onFault("projection"); }
    return false;
}
void Projection(void* proj,void* view,void* size,float worldScale) {
    originalProjection(proj,view,size,worldScale);
    if(!active() || !proj) return;
    Identity id{};
    if(!classifyProjection(proj,id)) return;
    const auto ui=view ? inkCamera(&view) : MarkerCamera{};
    std::lock_guard<std::mutex> lock(rootLock);
    const auto previous=roots.epoch;
    roots.update(proj,id,true,ui,GetTickCount64());
    if(previous!=roots.epoch)ownershipEpoch.store(roots.epoch,std::memory_order_relaxed);
}
void Paint(void* w,void* ctx) {
    if(!active() || owned!=Kind::None || !w) return originalPaint(w,ctx);
    Registry::Root r;
    bool found=false;
    if(roots.possible(w)){
        std::lock_guard<std::mutex> lock(rootLock);
        found=roots.find(w,GetTickCount64(),r);
    }
    if(found && hud(w,r.id)){
        paintCamera=r.ui;
        owned=Kind::Mappin;
    }else{
        owned=projectedLabel(w);
        if(owned==Kind::None)return originalPaint(w,ctx);
        paintCamera={};
    }
    struct OwnedGuard { ~OwnedGuard(){owned=Kind::None;} } guard;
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
    auto owner=read<void*>(batch,abi::batchOwner);
    if(!owner) return result;
    auto base=read<uintptr_t>(owner,0);
    auto delta=uintptr_t(result)-base;
    if(!base || delta%abi::recordStride) return result;
    auto index=delta/abi::recordStride;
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
    if(owned!=Kind::None && paintCamera.stamp>p->ui.stamp) p->ui=paintCamera;
    if(index>p->count) std::memset(p->flags+p->count,0,index-p->count);
    p->flags[index]=uint8_t(owned);
    p->count=index+1;
    return result;
}
bool tagged(void* record,MarkerCamera& ui,Kind& kind) {
    std::lock_guard<std::mutex> lock(poolLock);
    for(const auto& p:pools) {
        auto d=uintptr_t(record)-p.base;
        if(d<p.count*abi::recordStride && d%abi::recordStride==0 && GetTickCount64()-p.stamp<350) {
            if(!p.flags[d/abi::recordStride]) return false;
            kind=Kind(p.flags[d/abi::recordStride]); ui=p.ui;return true;
        }
    }
    return false;
}
struct Stream { void* geometry; uint8_t* vertices; uint32_t count; };
using Emit=void(*)(void*,void*,Stream*);
Emit originalQuad{},originalTriangles{};
void emit(Emit fn,void* ctx,void* record,Stream* stream) {
    MarkerCamera ui{}; Kind kind{};
    if(!active() || !stream || !tagged(record,ui,kind)) return fn(ctx,record,stream);
    auto first=stream->count;
    fn(ctx,record,stream);
    if(!stream->vertices || stream->count<=first || stream->count-first>65536) return;
    {
        float x=1e8f,y=x,right=-x,bottom=-x;
        for(auto i=first;i<stream->count;++i) {
            const auto v=stream->vertices+size_t(i)*abi::vertexStride;
            const auto vx=read<float>(v,0),vy=read<float>(v,4);
            x=std::min(x,vx); y=std::min(y,vy);
            right=std::max(right,vx); bottom=std::max(bottom,vy);
        }
        if(right>x && bottom>y) region(x,y,right,bottom,false,ui,kind);
    }
}
void Quad(void* ctx,void* r,Stream* s) { emit(originalQuad,ctx,r,s); }
void Triangles(void* ctx,void* r,Stream* s) { emit(originalTriangles,ctx,r,s); }
void (*originalText)(void*,void*,void*);
void Text(void* r,void* ctx,void* data) {
    MarkerCamera ui{}; Kind kind{};
    if(active() && r && tagged(r,ui,kind)) {
        float x=read<float>(r,abi::textX),y=read<float>(r,abi::textY);
        region(x,y,x,y,true,ui,kind);
    }
    originalText(r,ctx,data);
}
bool install() {
    const auto& image=engine_image();
    if(!image.build) return false;
    struct Site { const cp_profile::Site* spec; void* hook; void** original; const char* label; };
#define SITE(fn) {&image.build->fn,reinterpret_cast<void*>(&fn),reinterpret_cast<void**>(&original##fn),"CP2077 marker " #fn}
    const Site sites[]={SITE(MappinUpdate),SITE(MappinPosition),SITE(Paint),SITE(Allocate),
                        SITE(Quad),SITE(Triangles),SITE(Text)};
#undef SITE
    unsigned mismatches=0;
    uint8_t* resolved[7]{};
    for(size_t i=0;i<7;++i) {
        resolved[i]=image.resolve(*sites[i].spec);
        if(!resolved[i]) ++mismatches;
    }
    if(mismatches) {
        logf(Log::warning,"CP world marker fix: %u of 7 sites mismatched. No marker hooks installed.",mismatches);
        return false;
    }
    for(size_t i=0;i<7;++i)
        if(!hooks::hook_function(resolved[i],sites[i].hook,sites[i].original,sites[i].label) || !*sites[i].original) return false;
    if(auto* proj=image.resolve(image.build->Projection))
        hooks::hook_function(proj,reinterpret_cast<void*>(&Projection),
                             reinterpret_cast<void**>(&originalProjection),"CP2077 marker Projection");
    return true;
}
// Caller has disabled collection and holds faultLock. Keep the live hooks.
void clearCapture() {
    {
        std::lock_guard<std::mutex> lock(rootLock);
        roots.clear();
    }
    {
        std::lock_guard<std::mutex> lock(poolLock);
        for(auto& p:pools) { p.owner=nullptr; p.base=0; p.stamp=0; p.count=0; p.ui={}; }
    }
    {
        std::lock_guard<std::mutex> lock(regionLock);
        lastLookup=0;
        pairing={};
        for(auto& a:regionRing) { a.count=a.extras=0; a.stamp=0; a.ui={}; }
    }
}
} // namespace marker
