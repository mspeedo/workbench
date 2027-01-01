#include "host.h"
#include <cassert>
#include <thread>
#include <vector>

using namespace fw_live;
static void wait_for_worker(Result expected) {
    for (unsigned i=0; busy.load() && i<10000; ++i) Sleep(1);
    assert(!busy.load() && status.load()==expected);
}
static void load(const wchar_t* name,Result expected) {
    assert(CopyFileW(name,L"FrameWarpEngine.dll",FALSE));
    assert(request(false));
    wait_for_worker(expected);
}
int main() {
    assert(request(true));
    wait_for_worker(Result::no_previous);
    assert(request(false));
    wait_for_worker(Result::copy_failed);
    load(L"a.dll",Result::loaded);
    FWAdapter before{},after{};
    active.api.adapter("",FW_CYBERPUNK,&before);
    const auto first_engine=engine_generation;
    assert(active.module && previous.api.version && !previous.module);
    FWBurstPacer state{};
    assert(Lease{}->pace(&state,5,0,4,100000,1000,1000000)==0);
    auto reference=state;
    {
        Lease frame;
        { Lease inner; assert(reading && inner->version==frame->version); }
        assert(reading);
        assert(frame->version==1 && frame->horizon(10,0,10,40)==20);
        assert(CopyFileW(L"b.dll",L"FrameWarpEngine.dll",FALSE));
        assert(request(false));
        assert(!request(true));
        Sleep(25);
        assert(busy && Lease{}->version==1);
    }
    assert(!reading);
    wait_for_worker(Result::loaded);
    assert(engine_generation==first_engine+1);
    active.api.adapter("",FW_CYBERPUNK,&after);
    assert(after.depth_scale==2 && after.optics[1]==999 && active.api.rig.markers[0]==999);
    assert(Lease{}->horizon(10,0,10,40)==40);
    assert(Lease{}->pace(&state,5,1,4,100050,1000,1000000)==
           r2w::burst_pace_deadline(reference,5,1,4,100050,1000,1000000));
    load(L"bad.dll",Result::mismatch);
    load(L"probe.dll",Result::failed_probe);
    load(L"missing.dll",Result::mismatch);
    assert(active.api.version==2 && previous.api.version==1);
    assert(request(true));
    wait_for_worker(Result::restored);
    assert(engine_generation==first_engine+2);
    active.api.adapter("",FW_CYBERPUNK,&after);
    assert(before.depth_scale==after.depth_scale && before.optics[1]==after.optics[1] && active.api.rig.markers[0]!=999);
    assert(Lease{}->horizon(10,0,10,40)==20);
    std::atomic<bool> stop{false};
    std::vector<std::thread> readers;
    for (int i=0;i<4;i++) readers.emplace_back([&]{
        while (!stop.load()) {
            {
                Lease frame;
                const auto version=frame->version;
                assert(Lease{}->horizon(10,0,10,40)==(version==1 ? 20 : 40));
            }
            Sleep(1);
        }
    });
    for(int i=0;i<32;i++) load(i%2 ? L"a.dll" : L"b.dll",Result::loaded);
    stop=true;
    for(auto& reader:readers) reader.join();
    discard(previous);
    discard(active);
    assert(DeleteFileW(L"FrameWarpEngine.dll"));
    puts("Windows live reload tests passed");
}
