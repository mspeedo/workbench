"""Apply once in chasmlol v0.6.0 with the pinned MFG source beside it."""
from pathlib import Path

mfg = Path('../mfg/src/addons/mfgunlock')

def patch(path, *pairs):
    path = Path(path)
    body = path.read_text(encoding="utf-8")
    for old, new in pairs:
        assert old in body, (path, old)
        body = body.replace(old, new)
    path.write_text(body, encoding="utf-8")

addon = mfg / 'addon.cpp'
body = addon.read_text(encoding="utf-8")
patch(addon,
      (body[body.index('extern "C" __declspec(dllexport) constexpr const char* NAME'):body.index('BOOL APIENTRY DllMain')], ''),
      ('BOOL APIENTRY DllMain', 'extern "C" BOOL APIENTRY MfgLifecycle'),
      ('if (!reshade::register_addon(h_module)) return FALSE;', ''),
      ('reshade::unregister_addon(h_module);', ''),
      ('framewarp::Register();', ''), ('framewarp::Unregister();', ''))
patch(mfg / 'addon_framewarp.inl',
      ('inline bool Enabled() { return Setting(kEnabled) != 0; }', 'inline bool Enabled() { return false; }'),
      ('inline void DrawSection() {', 'inline void DrawSection() { return;'))

# FrameWarp imports the Streamline exports through the game's import table.
# MFG wraps those exports internally. Preserve the native forwarding calls.
# Only plain integers cross the two distinct Streamline type definitions.
with addon.open('a', encoding='utf-8') as out:
    out.write(r'''
extern "C" bool MfgControlsMultiplier() {
  using namespace mfgunlock::framecount;
  return g_addon_enabled.load() &&
    (g_dynamic_mfg_enabled.load() || g_force_multiplier.load() >= 2u);
}
extern "C" unsigned MfgGenerated(unsigned fallback) {
  using namespace mfgunlock::framecount;
  if (!g_addon_enabled.load()) return fallback;
  if (g_dynamic_mfg_enabled.load()) {
    const unsigned live = g_latency_guard_live_multiplier.load();
    if (live >= 2 && live <= 6) return live - 1;
  }
  if (g_effective_request_seen.load(std::memory_order_acquire)) {
    const unsigned accepted = g_last_effective_generated.load();
    if (accepted >= 1 && accepted <= 5) return accepted;
  }
  return fallback;
}
''')

src = Path('src/framewarp.cpp')
# ReShade calls AddonInit after loading the pinned library. Register once,
# initialize MFG before redirect_all, unwind before releasing the host.
patch(src,
      ('namespace sl\n', '''extern "C" BOOL APIENTRY MfgLifecycle(HMODULE, DWORD, LPVOID);
extern "C" bool MfgControlsMultiplier();
extern "C" unsigned MfgGenerated(unsigned);
// Keep FrameWarp's local Streamline declarations separate from the SDK.
#define sl chasm_sl
namespace sl
'''),
      ('if (!reshade::register_addon(addon_module, reshade_module))\n\t\treturn false;',
       '''if (!reshade::register_addon(addon_module, reshade_module))
        return false;
    if (!MfgLifecycle(addon_module, DLL_PROCESS_ATTACH, nullptr))
    {
        reshade::unregister_addon(addon_module, reshade_module);
        return false;
    }'''),
      ('g_cap.target.store(0);\n\treshade::unregister_addon',
       '''g_cap.target.store(0);
    MfgLifecycle(addon_module, DLL_PROCESS_DETACH, nullptr);
    reshade::unregister_addon'''),
      ('const int mult = g_fg_mult.load(std::memory_order_relaxed);',
       'const int mult = MfgControlsMultiplier() ? 0 : g_fg_mult.load(std::memory_order_relaxed);'),
      ('g_fg_requested.store(result == 0 ? own : 0);',
       'g_fg_requested.store(result == 0 ? MfgGenerated(own) : 0);'),
      ('g_fg_requested.store(result == 0 ? want : 0);',
       'g_fg_requested.store(result == 0 ? MfgGenerated(want) : 0);'),
      ('const auto count = g_fg_requested.load(std::memory_order_relaxed);',
       '''const auto requested = g_fg_requested.load(std::memory_order_relaxed);
    const auto count = requested && MfgControlsMultiplier() ? MfgGenerated(requested) : requested;'''),
      ('\t\tconst int most = g_fg_most.load() != 0 ?',
       '''        if (MfgControlsMultiplier())
        {
            ImGui::TextUnformatted("Multiplier controlled by MFG Unlock");
            const auto sent = g_fg_requested.load();
            if (sent && g_dlssg_asked.load())
                ImGui::Text("MFG multiplier estimate: %ux", MfgGenerated(sent)+1);
        }
        else
        {
        ImGui::TextUnformatted("For higher multipliers use the MFG Unlock tab.");
        const int most = g_fg_most.load() != 0 ?'''),
      ('tip("How many pictures are shown for each frame the game draws.");',
       'tip("How many pictures are shown for each frame the game draws.");\n        }'))

# Build both components against exactly the same ReShade/ImGui ABI.
from shutil import copytree
sdk = Path('../renodx/external/reshade')
copytree('deps/reshade/include',sdk / 'include',dirs_exist_ok=True)
copytree('deps/imgui',sdk / 'deps/imgui',dirs_exist_ok=True,
         ignore=lambda path, names: [n for n in names if n=='.git'])
patch('build.bat',
    (r'src\framewarp.cpp src\latewarp.cpp /Fo:build',
     r'src\framewarp.cpp src\latewarp.cpp ..\mfg\build\mfgunlock_addon_compile.dir\Release\addon.obj /Fo:build'),
    ('dxguid.lib user32.lib advapi32.lib version.lib',
     r'dxguid.lib user32.lib advapi32.lib version.lib ..\renodx\external\Detours\lib.X64\detours.lib gdi32.lib shell32.lib ole32.lib uuid.lib comdlg32.lib'))

# Test the modified FrameWarp call site without loading a real game or driver.
patch('tests/camera.cpp', ('#include "test_addon.cpp"', '''#include "test_addon.cpp"
static bool force_test=false;
extern "C" bool MfgControlsMultiplier() { return force_test; }
extern "C" unsigned MfgGenerated(unsigned n) { return force_test ? 3u : n; }
extern "C" BOOL APIENTRY MfgLifecycle(HMODULE,DWORD,LPVOID) { return TRUE; }
static void check_mfg_route() {
    alignas(16) uint32_t data[64]{};
    auto* mode = data + sizeof(sl::BaseStructure)/sizeof(uint32_t);
    mode[0]=1; mode[1]=1;
    static uint32_t received;
    g_dlssg_set_options=[](const sl::ViewportHandle&,const sl::BaseStructure& opts)->uint32_t{
        received=reinterpret_cast<const uint32_t*>(&opts)[sizeof(sl::BaseStructure)/sizeof(uint32_t)+1];
        return 0;
    };
    g_fg_mult.store(3);
    g_fg_test.store(3);
    const auto call = [&] {on_dlssg_set_options(*reinterpret_cast<const sl::ViewportHandle*>(data+32),
        *reinterpret_cast<const sl::BaseStructure*>(data));};
    call();
    assert(received==2 && mode[1]==1 && g_fg_requested.load()==2);
    force_test=true;
    call();
    assert(received==1 && mode[1]==1 && g_fg_requested.load()==3);
    mode[0]=0;
    call();
    assert(g_fg_requested.load()==0);
    force_test=false;
    g_fg_test.store(0); g_fg_mult.store(0); g_dlssg_set_options=nullptr;
}
'''), ('int main(int argc, char **argv)\n{','int main(int argc, char **argv)\n{\n    check_mfg_route();'))

# Match FrameWarp and the dynamic-runtime NGX import library (/MD).
patch('../mfg/tests/CMakeLists.txt',
      ('set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")',
       'set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")'))
