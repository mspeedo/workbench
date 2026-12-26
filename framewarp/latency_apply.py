for name in ('latency.h','latency.inc','latency_ui.inc','latency_gpu.h'):
    Path('src',name).write_text(insert(name),encoding='utf-8')
edit("camera.h",'#pragma once','#pragma once\n#include "latency.h"')
cp_after("camera.h",'bool mouse_at_f(int64_t qpc, double& x, double& y, bool* sampled = nullptr);',
         'void movement_reports(int64_t start,int64_t end,latency::Reports& reports);')
edit("camera.cpp",'double mouse_packet_period_qpc() {','''void movement_reports(int64_t start,int64_t end,latency::Reports& reports){
    std::lock_guard<std::mutex> lock(g_mouse_mutex);
    for(int i=0;i<g_edge_n;++i){
        const auto t=g_edges[(g_edge_next+kMouse-1-i)%kMouse].qpc;
        if(t<=start)break;
        if(t<=end)reports.add(t);
    }
}
double mouse_packet_period_qpc() {''')
warp('    PanSample pan;','    PanSample pan;\n    int64_t historyThrough=0;')
cp_after("warp.cpp","                            v.pan.raw_x = ay;","                            if(covered)v.historyThrough=v.pan.aim_time;")
cp_after("warp.cpp","static PresentTrace present_trace;",'#include "latency.inc"')
cp_after("warp.cpp","    present_trace.begin(swapchain,frame,trace_entry,foreground,mx,my);",
         "    turnMeter.begin(swapchain,foreground,reinterpret_cast<ID3D12CommandQueue*>(queue->get_native()));")
cp_after("warp.cpp","        if(trace)trace->packet=packet_qpc;",'''        if(turnMeter.pending && submitted.fresh && submitted.valid && packet_qpc>0)
            turnMeter.end=submitted.historyThrough?std::min(packet_qpc,submitted.historyThrough):packet_qpc;''')
warp("void Warp::trace_finish(reshade::api::swapchain* sc) { present_trace.finish(sc); }",'''void Warp::trace_finish(reshade::api::swapchain* sc) {
    auto* row=sc==present_trace.chain?present_trace.row:nullptr;
    const auto now=qpc_now();
    present_trace.finish(sc);
    turnMeter.finish(sc,row,now);
}''')
edit("main.cpp",'    if(g_warp.capture_state()==1 && sc &&','    if((latency::show.load() || g_warp.capture_state()==1) && sc &&')
edit("main.cpp","void draw_overlay(reshade::api::effect_runtime*) {",'''#include "latency_ui.inc"
void draw_overlay(reshade::api::effect_runtime*) {''')
cp_after("main.cpp",'    if (ImGui::CollapsingHeader("Status", ImGuiTreeNodeFlags_DefaultOpen)) {','''        bool showLatency=latency::show.load();
        if(ImGui::Checkbox("Show mouse latency",&showLatency)){
            latency::lastUpdate=0;latency::show=showLatency;
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s","Move the mouse continuously. Measures Present return, GPU and matching refresh. F8 off uses real-frame Reflex marker estimates. Excludes mouse hardware and panel response.");''')
for action in ("register","unregister"):
    cp_after("main.cpp","            reshade::"+action+"_overlay(nullptr, &draw_overlay);",
             "            reshade::"+action+"_event<reshade::addon_event::reshade_overlay>(draw_turn_latency);")
# Capture the packet and the accumulated counts in the same GameInput read.
cp_after("hooks.cpp","struct FrameRef {","    std::atomic<int64_t> seenPacket{0};")
edit("hooks.cpp","        g_input.read(x, y);\n        FrameRef& r = g_refs[frame % 64];",
     """        const auto packet=g_input.read(x,y);
        FrameRef& r = g_refs[frame % 64];""")
cp_after("hooks.cpp","        r.frame.store(0, std::memory_order_relaxed);",
         "        r.seenPacket.store(type==kInputSample?packet:-packet,std::memory_order_relaxed);")
edit("hooks.cpp","bool frame_ref(uint32_t index, int64_t& acc_x, int64_t& acc_y, int64_t& qpc) {",
     """int64_t latency_packet(uint32_t index,unsigned& kind){
    const auto& r=g_refs[index%64];
    const auto f=r.frame.load(std::memory_order_acquire);
    if(!f || uint32_t(f)!=index || ms_since(r.qpc.load())>500.)return 0;
    const auto packet=r.seenPacket.load();
    if(r.frame.load(std::memory_order_acquire)!=f || !packet)return 0;
    kind=packet>0?2u:1u;
    return packet>0?packet:-packet;
}
bool frame_ref(uint32_t index, int64_t& acc_x, int64_t& acc_y, int64_t& qpc) {""")
cp_after("warp.cpp",'#include "hooks.h"','''#include "latency_gpu.h"
namespace r2w::hooks { int64_t latency_packet(uint32_t,unsigned&); }''')
warp("struct TraceGpu {","static latency::GpuRing turnGpu;\nstruct TraceGpu {")
cp_after("warp.cpp","    stop_latch();\n    wait_idle();","    turnGpu.release();")
cp_after("warp.cpp","void Warp::on_destroy_swapchain(reshade::api::swapchain*) {",
         "    turnGpu.release();turnMeter.chain=nullptr;latency::lastUpdate=0;")
warp("    barrier(L, bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);\n    if (FAILED(L->Close())) {",
     """    barrier(L, bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    if(turnMeter.pending && warped && !clean && target.fresh.marker &&
       turnGpu.ready(reinterpret_cast<ID3D12CommandQueue*>(queue->get_native()))){
        turnGpu.write(L,turnGpu.tail());
        turnMeter.stamped=true;
    }
    if (FAILED(L->Close())) {""")
warp("    native_queue->ExecuteCommandLists(1, lists);\n    if (trace) {",
     """    if(turnMeter.end)turnMeter.submitted=qpc_now();
    native_queue->ExecuteCommandLists(1, lists);
    if (trace) {""")
warp("    native_queue->Signal(g_dev.fence.Get(), value);\n    {\n        std::lock_guard<std::mutex> lock(s.cam_mutex);\n        s.cam = cam;",
     """    const HRESULT turnSignal=native_queue->Signal(g_dev.fence.Get(),value);
    if(turnMeter.stamped){
        if(SUCCEEDED(turnSignal))turnGpu.commit(turnMeter.serial,g_dev.fence.Get(),value);
        else turnGpu.broken=true;
    }
    {
        std::lock_guard<std::mutex> lock(s.cam_mutex);
        s.cam = cam;""")
cp_after("../tools/check_shaders.cpp",'#include "../src/cp_holo.h"','#include "../src/latency_gpu.h"')
cp_after("../tools/check_shaders.cpp","    ComPtr<ID3D12RootSignature> cs_rs, gfx_rs;",'''    {
        D3D12_COMMAND_QUEUE_DESC desc{};
        ComPtr<ID3D12CommandQueue> queue;
        if(FAILED(dev->CreateCommandQueue(&desc,IID_PPV_ARGS(&queue))))return 1;
        r2w::latency::GpuRing ring;
        if(!ring.ready(queue.Get())){
            std::puts("Latency: queue clock calibration unavailable, skipping GPU test");
        }else{
            unsigned seen=0;bool correct=true;
            for(unsigned pass=0;pass<2;++pass){
                for(unsigned i=0;i<ring.N;++i)
                    if(!ring.off(queue.Get(),1+i+pass*ring.N))return 1;
                if(ring.off(queue.Get(),99))return 1;
                if(FAILED(ring.offFence->SetEventOnCompletion(ring.next,nullptr)))return 1;
                ring.collect([&](uint64_t id,int64_t stamp){
                    ++seen;
                    if(id!=seen || stamp<=0 || stamp>r2w::qpc_now()+r2w::qpc_freq()/100)correct=false;
                });
            }
            std::printf("Latency GPU test: %u timestamps, calibration and ring reuse %s\\n",seen,correct?"OK":"failed");
            if(seen!=2*ring.N || !correct)return 1;
        }
        ring.release();
    }''')
