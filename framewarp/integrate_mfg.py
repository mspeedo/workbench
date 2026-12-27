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
      ('framewarp::Register();', ''), ('framewarp::Unregister();', ''),
      ('perfosd::Register();', ''), ('perfosd::Unregister();', ''),
      ('panelwin::Register();', ''), ('panelwin::Unregister();', ''),
      ('dlss5::Register();', ''), ('dlss5::RegisterXemfg();', ''), ('dlss5::Unregister();', ''),
      ('UpdateVramDiagnostics(swapchain);', ''),
      ('SampleFrameGenerationVram(swapchain);', ''),
      ('mfgunlock::vramtrace::Dump(mfgunlock::backend::Directory());', ''))
addon.write_text(
    '#ifndef MFGUNLOCK_LOCAL_LOW_OVERHEAD\n#define MFGUNLOCK_LOCAL_LOW_OVERHEAD 1\n#endif\n'
    + addon.read_text(encoding="utf-8"),
    encoding="utf-8",
)
patch(mfg / 'addon_framewarp.inl',
      ('inline bool Enabled() { return Setting(kEnabled) != 0; }', 'inline bool Enabled() { return false; }'),
      ('inline void DrawSection() {', 'inline void DrawSection() { return;'))
patch('src/main.cpp',
      ('NAME = "Universal FrameWarp";', 'NAME = "Universal FrameWarp + MFG";'),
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

# A scripted camera provides its own poses even if the desktop is unattended.
# Keep the normal game checks intact and require the opt-in benchmark protocol.
patch('src/warp.cpp',
      ('if (!g_settings.enabled) return "off";',
       '''if (!g_settings.enabled) return "off";
    if (bench_host() && GetEnvironmentVariableW(L"X36_FW_SETTINGS", nullptr, 0)) {
        unsigned long long index = 0;
        double t = 0, yaw = 0;
        if (bench_host()(&index, &t, 0, &yaw) > 0) return nullptr;
    }'''),
      ('st.frames_warped = g_frames_warped;', '''st.frames_warped = g_frames_warped;
    if (bench_host() && frame >= 90 && frame % 120 == 90 && !g_frames_warped && g_settings.enabled) {
        logf(Log::warning, "No benchmark warps at %llu: %s, NGX %s, SL %d, FG size %u",
            (unsigned long long)frame, st.state, g_lw.status, int(hooks::g_info.sl_hooked), unsigned(g_fg.cadence.size));
    }'''))

# Publish diagnostics at the end of sampling and on resets. Keep the existing
# snapshot lock for overlay readers, without taking it on every Present.
patch(addon, ('  mfgunlock::framecount::PublishLatencyGuardView();', ''))
patch(mfg / 'addon_latency.inl',
      ('  LARGE_INTEGER sample_begin{}, sample_end{};', '''  struct PublishOnExit {
    ~PublishOnExit() { mfgunlock::framecount::PublishLatencyGuardView(); }
  } publish_on_exit;
  LARGE_INTEGER sample_begin{}, sample_end{};'''),
      ('    return; // Never replay Reflex options', '''    mfgunlock::framecount::PublishLatencyGuardView();
    return; // Never replay Reflex options'''),
      ('    mfgunlock::framecount::internal::RefreshReflexTarget();\n  }\n  if (guard_mode',
       '    mfgunlock::framecount::internal::RefreshReflexTarget();\n    mfgunlock::framecount::PublishLatencyGuardView();\n  }\n  if (guard_mode'))
patch(header,
      ('    g_latency_guard_active_source_cap_fps.store(0, std::memory_order_relaxed);\n    g_latency_guard_epoch',
       '    g_latency_guard_active_source_cap_fps.store(0, std::memory_order_relaxed);\n    PublishLatencyGuardView();\n    g_latency_guard_epoch'),
      ('  ResetVramEstimate();\n  internal::ForgetOutputDescriptions();',
       '  PublishLatencyGuardView();\n  ResetVramEstimate();\n  internal::ForgetOutputDescriptions();'),
      ('  g_latency_guard_multiplier_override.store(0, std::memory_order_release);\n  g_latency_guard_epoch',
       '  g_latency_guard_multiplier_override.store(0, std::memory_order_release);\n  PublishLatencyGuardView();\n  g_latency_guard_epoch'))

# Stage the tagged states before acquiring the table lock. Preserve original
# order, duplicate updates and the 64-tag input limit.
patch(mfg / 'tag_states.hpp',
      ('inline void Record(const void* resource, uint32_t state) {\n  if (resource == nullptr) return;\n  AcquireSRWLockExclusive(&lock);',
       'inline void RecordLocked(const void* resource, uint32_t state) {'),
      ('if (entry.resource == resource) slot = &entry;',
       'if (entry.resource == resource) { slot = &entry; break; }'),
      ('  *slot = {resource, state};', '''  *slot = {resource, state};
}

inline void RecordBatch(const Entry* batch, uint32_t count) {
  if (!count) return;
  AcquireSRWLockExclusive(&lock);
  for (uint32_t i = 0; i < count; ++i)
    RecordLocked(batch[i].resource, batch[i].state);'''),
      ('// The tagged state,', '''inline void Record(const void* resource, uint32_t state) {
  if (!resource) return;
  const Entry entry{resource, state};
  RecordBatch(&entry, 1);
}

// The tagged state,'''),
      ('if (entry.resource == resource && resource != nullptr) state = entry.state;',
       'if (entry.resource == resource && resource != nullptr) { state = entry.state; break; }'))
patch(header,
      ('''  for (uint32_t i = 0; i < count && i < 64; ++i)
    if (tags[i].resource != nullptr && tags[i].resource->native != nullptr)
      tagstates::Record(tags[i].resource->native, tags[i].resource->state);''',
       '''  tagstates::Entry batch[64];
  uint32_t used = 0;
  for (uint32_t i = 0; i < count && i < 64; ++i)
    if (const auto* resource = tags[i].resource; resource && resource->native)
      batch[used++] = {resource->native, static_cast<uint32_t>(resource->state)};
  tagstates::RecordBatch(batch, used);'''))

# The interposer owns this export too. Only install in STALKER 2, and
# inspect metadata only while the game's checkbox is on. Never submit twice.
patch(header,
      ('namespace mfgunlock::framecount {', '''extern "C" bool WarpStalkerProcess();
extern "C" void ObserveStalkerEval(std::uint32_t,const void*,std::uint32_t);
namespace mfgunlock::framecount {'''),
      ('inline SetTagFn g_real_set_tag = nullptr;', '''inline PFun_slEvaluateFeature* s2_real_eval = nullptr;
inline sl::Result S2Evaluate(sl::Feature feature, const sl::FrameToken& frame,
                             const sl::BaseStructure** inputs, uint32_t count, sl::CommandBuffer* cmd) {
  if (!s2_real_eval) return sl::Result::eErrorNotInitialized;
  ObserveStalkerEval(static_cast<uint32_t>(feature),inputs,count);
  return s2_real_eval(feature,frame,inputs,count,cmd);
}
inline SetTagFn g_real_set_tag = nullptr;'''),
      ('  if (GetProcAddress(interposer, "slSetTag") != nullptr) {', '''  if (WarpStalkerProcess() && GetProcAddress(interposer,"slEvaluateFeature"))
    hooks.push_back({"slEvaluateFeature",reinterpret_cast<void**>(&internal::s2_real_eval),
                     reinterpret_cast<void*>(&internal::S2Evaluate)});
  if (GetProcAddress(interposer, "slSetTag") != nullptr) {'''))

# Read the same SDK fields MFG consumes. Some hosts populate a descriptor
# without constructing the nested BaseStructure. Normalize a private copy
# for our observer only. Always leave the game's actual arguments untouched.
patch(header,
    ('  ObserveWarpTags(nullptr, &viewport, tags, count, command_buffer);',
     '  S2ObserveBatch(nullptr, &viewport, tags, count, command_buffer);'),
    ('  ObserveWarpTags(&frame, &viewport, tags, count, command_buffer);',
     '  S2ObserveBatch(&frame, &viewport, tags, count, command_buffer);'),
    ('extern "C" bool WarpStalkerProcess();', '''extern "C" bool WarpStalkerProcess();
extern "C" bool WarpStalkerEnabled();
extern "C" void WarpStalkerNormalized(uint32_t);
inline void S2ObserveBatch(const void* frame,const void* viewport,const sl::ResourceTag* tags,
                           uint32_t count,sl::CommandBuffer* cmd) {
  if (!tags || !count || count>64 || !WarpStalkerEnabled()) {
    ObserveWarpTags(frame,viewport,tags,count,cmd);
    return;
  }
  static_assert(offsetof(sl::ResourceTag,resource)==32 && offsetof(sl::Resource,native)==40 &&
                offsetof(sl::Resource,state)==64, "Check the Streamline SDK layout");
  const unsigned char zeros[16]={};
  bool fix[64]{};
  bool any=false;
  for (uint32_t i=0;i<count;++i) {
    const auto& tag=tags[i];
    const auto* r=tag.resource;
    if (r && !memcmp(&tag.structType,&sl::ResourceTag::s_structType,16) &&
        !memcmp(&r->structType,zeros,16) && r->structVersion<=1 && r->type==sl::ResourceType::eTex2d &&
        r->native && r->state!=UINT32_MAX && static_cast<uint32_t>(tag.lifecycle)<=2) {
      fix[i]=true;
      any=true;
    }
  }
  if (!any) { ObserveWarpTags(frame,viewport,tags,count,cmd); return; }
  // Keep the frame and viewport. The observer consumes each description synchronously.
  for (uint32_t i=0;i<count;++i) {
    if (!fix[i]) { ObserveWarpTags(frame,viewport,&tags[i],1,cmd); continue; }
    const auto& r=*tags[i].resource;
    sl::Resource resource(r.type,r.native,r.state);
    sl::ResourceTag local(&resource,tags[i].type,tags[i].lifecycle,&tags[i].extent);
    WarpStalkerNormalized(static_cast<uint32_t>(local.type));
    ObserveWarpTags(frame,viewport,&local,1,cmd);
  }
}'''))
