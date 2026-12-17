// Only the opt-in benchmark executable exports this read-only interface.
// Keep readback memory alive until the owning frame slot's fence completes.
using HostPose = int (*)(unsigned long long*,double*,double,double*);
static HostPose bench_host() {
    static auto fn=reinterpret_cast<HostPose>(GetProcAddress(GetModuleHandleW(nullptr),"FrameWarpBenchV1"));
    return fn;
}
static std::wstring bench_dir() {
    wchar_t d[32768];
    const DWORD n=GetEnvironmentVariableW(L"X36_BENCH_CAPTURE_DIR",d,32768);
    return n && n<32768 ? std::wstring(d)+L"\\" : L"";
}
struct BenchSlot {
    ComPtr<ID3D12QueryHeap> heap;
    ComPtr<ID3D12Resource> times, pixels;
    UINT64 frequency=0, seq=0, index=0, size=0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    double t=0, cpu=0, lead=0, yaw=0, error=0, stamp=0;
    int mode=0;
    int fresh=0, held=0, current=0, used=0, latest=0; double age=0,span=0; int64_t sample=0, first=0; int  phase=0, height=0;
    bool probe=false;
    bool generated=false, ok=false, pending=false, grab=false, comparable=false;
};
