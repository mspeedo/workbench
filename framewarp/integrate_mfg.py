"""Run in the pinned Reflex2Warp checkout after apply.py."""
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
patch('src/main.cpp',
      ('Universal FrameWarp (preview)', 'Universal FrameWarp + MFG (preview)'),
      ('BOOL APIENTRY DllMain', 'extern "C" BOOL APIENTRY MfgLifecycle(HMODULE, DWORD, LPVOID);\nBOOL APIENTRY DllMain'),
      ('if (!reshade::register_addon(module)) return FALSE;', '''if (!reshade::register_addon(module)) return FALSE;
            if (!MfgLifecycle(module, reason, reserved)) {
                reshade::unregister_addon(module);
                return FALSE;
            }'''),
      ('case DLL_PROCESS_DETACH:', 'case DLL_PROCESS_DETACH:\n            MfgLifecycle(module, reason, reserved);'))

# Detours owns the Streamline exports. Forward observations before the
# original call, including tags which have no frame token.
hooks = Path('src/hooks.cpp').read_text(encoding='utf-8')
start = hooks.index('    bool any = false;', hooks.index('void install_sl()'))
end = hooks.index('\n}', start)
patch('src/hooks.cpp',
      (hooks[start:end], '    // The shared observer marks the hook active on first use.'),
      ('return g_set_tag_orig(viewport, tags, count, cmd);', 'return 0;'),
      ('return g_set_tag_frame_orig(frame, viewport, tags, count, cmd);', 'return 0;'),
      ('return g_set_constants_orig(values, frame, viewport);', 'return 0;'),
      ('}  // namespace r2w::hooks', '''
extern "C" void ObserveWarpTags(const void* frame, const void* viewport, const void* tags, uint32_t count, void* cmd) {
    g_info.sl_hooked = true;
    if (frame) hk_set_tag_for_frame(frame, viewport, tags, count, cmd);
    else hk_set_tag(viewport, tags, count, cmd);
}
extern "C" void ObserveWarpCamera(const void* values, const void* frame, const void* viewport) {
    g_info.sl_hooked = true;
    hk_set_constants(values, frame, viewport);
}
}  // namespace r2w::hooks'''))
header = mfg / 'framecount.hpp'
s = header.read_text(encoding='utf-8')
for name, call in [
    ('SetTag', 'ObserveWarpTags(nullptr, &viewport, tags, count, command_buffer);'),
    ('SetTagForFrame', 'ObserveWarpTags(&frame, &viewport, tags, count, command_buffer);'),
    ('SetConstants', 'ObserveWarpCamera(&values, &frame, &viewport);')]:
    start = s.index('inline sl::Result Hooked' + name + '(')
    end = s.index('return sl::Result::eErrorNotInitialized;', start)
    end = s.index('\n', end)
    s = s[:end] + '\n  ' + call + s[end:]
header.write_text('''#include <cstdint>
extern "C" void ObserveWarpTags(const void*, const void*, const void*, std::uint32_t, void*);
extern "C" void ObserveWarpCamera(const void*, const void*, const void*);
''' + s, encoding='utf-8')

with open('CMakeLists.txt', 'a', encoding='utf-8') as out:
    out.write('''
set(external "${CMAKE_CURRENT_SOURCE_DIR}/../renodx/external")
target_sources(reflex2warp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../mfg/build/mfgunlock_addon_compile.dir/Release/addon.obj")
target_link_libraries(reflex2warp PRIVATE "${external}/Detours/lib.X64/detours.lib" user32 gdi32 shell32 ole32 uuid comdlg32 advapi32 version)
''')

# Use API 20 consistently, including the render pass callbacks.
from shutil import copytree
sdk = Path('../renodx/external/reshade')
copytree('third_party/reshade/include', sdk / 'include', dirs_exist_ok=True)
copytree('third_party/imgui', sdk / 'deps/imgui', dirs_exist_ok=True)
