# FrameWarp live development, Phase 8, ABI 4

Use only offline in single-player games that permit add-ons. Exit once, back up your installation and remove the old reflex2warp.addon64 from ReShade discovery. Install FrameWarpHost.addon64 and FrameWarpEngine.dll together in a writable add-on folder. Keep your production INI and existing dependencies. Follow START-HERE.md for gameplay settings only. Do not load both hosts.

The host attempts a local load on first D3D12 startup. Check Development in the ReShade add-on settings for the active version and commit. Built-in means the host is using its compiled fallback. To test another trusted build replace FrameWarpEngine.dll beside the host, then click Reload engine. Restore previous engine swaps the two resident versions for this session. Replace the disk file too if you want to keep that version next launch. A native DLL runs with the game's privileges. ABI validation does not authenticate code or contain crashes.

Use a matching full installation before loading ABI 4 engines. Each bridge pins the branch that built it. The candidate uses `test/framewarp-phase8-production` and production uses `feat/universal-framewarp-mfg`. Both use `.github/workflows/framewarp.yml`. Timing profiles in live/profiles.h and the shared classifier in live/calibrate.h reload with the engine. A successful swap or restore resets calibration at the next in-band picture. Record each build separately for exact replay. Engine-only runs publish an updated replay executable separately.

Reload covers FG lead, horizon, camera turn scale, mouse rotation, subpixel interpolation, smoothing, marker bias, radial limiting, burst deadlines, HUD coverage, blit shader parameters, Cyberpunk weapon and hand projection, and the trace deadline overrun calculation. CPU state including pan history and burst timing stays in the host. The engine is synchronous, reentrant and stateless. Never keep borrowed pointers, start threads, register callbacks, allocate shared objects or submit GPU work from the DLL. Change the ABI version for incompatible contracts and restart with a matching host.

Hooks, input acquisition, device and swapchain, D3D12 command recording, fence retirement, general renderer shaders, native game hooks and presentation remain host code and require restart. The worker stages a unique DLL, validates the table and smoke-tests it before taking the exclusive gate. Older readers finish before publication. GPU commands reference only host-owned resources, so reload adds no GPU wait. Engine-only builds publish a DLL for an installed compatible host. Use a full build for first install.

## Reloadable game adapters

Install the Phase 8 host, DLL and optional bridge together once. Upgrade the full package even from a Phase 7 ABI 4 installation to get recording diagnostics, marker caching and synchronized braking options. Use Development → Reload engine and Restore previous engine for local tests. The bridge is optional. No extra adapter DLL is required.

- The engine receives scalar observations. The host owns the original callbacks, game structures, root signatures and D3D12 objects. Native memory layouts, hooking a new game function and changing the resource layout require a matching host.
- `live/adapters.h` provides rules for shader classification, blend type, output size, weapon depth/dilation, HUD mask reuse, camera up axis and reticle brightness. `live/rig.h` supplies Cyberpunk bone and weapon names as hashes. Changing those hashes invalidates rig caches on the next active bounds calculation. Keep the nine player slots in order.
- `live/prediction.h` and `live/forecast.h` compute camera lead from mouse windows. The host retains braking history and owns the previous STALKER yaw undo. Do not retain input pointers.
- `cp_holo.hlsl` and `cp_pack.hlsl` travel in the engine DLL. The first active reticle frame after a source change compiles a replacement pair. This can hitch once. Keep the root signatures, registers, packed tile format, entry points and thread group size. The host discards failed replacements and reports status in Development. Check ReShade.log for compiler errors. The last compatible shader pair may remain active even though other adapter logic has changed. Restore the previous engine to roll back the entire experiment.
- The host retains pipeline metadata for reclassification. Cyberpunk capture must be installed at startup. STALKER 2 retains its existing FP16 post-upscale rules. Both use host-side draw filters. No engine function runs per draw.

### Another game

To cache blended shader IDs for another game, enable **Generic pipeline capture** in Development and restart once, or set `LivePipelineCapture=1` under `[Reflex2Warp]` before launching. This option defaults off. No generic draws are redirected until a matching DLL supplies both an explicit shader list and a blend mask. These are capture rules for the existing FP16, depth-attached overlay path. They do not automatically find a game's HUD.

In `adapter()`, match the exact lowercase executable basename and set `translucent[]` to the required 64-bit FNV-1a pixel shader hashes. Set `blend_mask` using bit values 1 for additive, 2 for alpha and 4 for transmittance. Set `exact_size=1` to require output dimensions. Other render-target formats, missing coverage, unowned frames and depth-writing draws stay native. Keep generic games under FW_GENERIC. Disabling capture stops new redirects. Restart to unload the callbacks.

For validation, compare unchanged settings before and after reload, then restore during gameplay. Check slow pans, ADS, stop/reverse, weapon edges, idle handoff, reticle position and brightness in both 4× and 6×. For shader edits, confirm **Reticle shaders** reads **Ready** after an eligible frame.

## Private deployment

Install the full build once with the game closed. Put FrameWarpBridge.exe next to FrameWarpHost.addon64 and FrameWarpEngine.dll. Keep Reflex2Warp.ini and the existing NVIDIA dependencies. Do not mix host and bridge builds. The bridge runs separately, polls GitHub every five seconds and exits when the host closes the session. No Python or GitHub CLI installation is needed on the gaming PC.

Keep your private mspeedo/x36-bridge-mailbox token in token.txt beside the bridge. It requires Contents read/write on that mailbox. Resolution order is X36_BRIDGE_TOKEN, adjacent token.txt, Windows DPAPI credential and the existing per-user X36Bridge token.txt. The Actions download uses actions-token.txt beside the bridge when present, otherwise the existing credential. If access fails, use a separate fine-grained token restricted to mspeedo/workbench with Actions read and Contents read in actions-token.txt. Never send tokens in chat or commit them.

Open Development and enable remote development and verified engine updates. Both settings persist in the existing INI. Changing either permission starts a fresh session or stops it. Stop remote development clears both checkboxes and invalidates outstanding work. The currently active engine keeps running. Restore previous engine switches back immediately for the session. Exit the game to return to the installed DLL. Remote builds never replace that file.

Use only a trusted local folder and restrict mailbox and development branch writers. The private mailbox designates a run. It cannot provide URLs, executable payloads, commands, paths or hashes. The bridge authenticates the ZIP online using the GitHub Actions API over HTTPS, checking repository ID, exact workflow path and pinned workflow contents, first successful push attempt, development branch head and GitHub's SHA-256 digest. The host checks the staged DLL digest before loading it, then validates the embedded commit, ABI and probes. This trusts GitHub, its runners, the installed companion and the developer branch. It does not sandbox native code or verify an offline publisher signature.

### Operator protocol

Read framewarp/live/status.json in the private mailbox and match the eight-digit session prefix in the overlay. Ignore stale sessions and check framewarp/live/sessions/SESSION/closed.json. Use the full 32-digit session and the request path in status. This channel is separate from framewarp/status.json and diagnostic requests. Only use one active game per mailbox discovery pointer.

Send one request at a time with an increasing positive sequence number. Replace an existing request using its current blob SHA. After the engine build has completed successfully, use the numeric Actions run ID and full lowercase commit SHA of the current development branch head.

```json
{"session":"SESSION","seq":1,"op":"status"}
{"session":"SESSION","seq":2,"op":"deploy","run":123456789,"commit":"FULL_COMMIT"}
{"session":"SESSION","seq":3,"op":"restore"}
```

Wait for framewarp/live/sessions/SESSION/SEQ.json and compare active, version, previous, initialization and result. Malformed or replayed requests produce rejected.json. Both deploy and restore require local update permission. On the test branch, only engine source changes in live/engine.cpp, live/engine.h, live/weapon.h, live/profiles.h, live/calibrate.h, live/adapters.h, live/rig.h, live/prediction.h, live/forecast.h, cp_holo.hlsl, cp_pack.hlsl, fresh_mouse.h and fg_lead.h qualify for incremental builds. All other tracked FrameWarp or workflow changes conservatively require the matching full install. A new successful push is required after a failed run. No automatic updates, camera control or capture jobs are enabled by this channel.

## Verification

Run `framewarp\live\build.cmd` from the repository root in an x64 MSVC developer prompt with a clean live-tests directory. The C caller checks sizes and behavior. The Windows harness swaps two distinct algorithms, rejects bad tables and failed probes, carries pacing state across versions and reloads under concurrent readers. Full CI also runs production timing tests, MFG policy tests and the upstream frame, shader and composite checks.

For a separate Linux comparison, run the following from the repository root with production commit d36d1c3 available locally.

```sh
python3 framewarp/live/embed.py
tmp=$(mktemp -d)
git show d36d1c358b34472409bd1cbf7c6294cedb404f94:framewarp/fresh_mouse.h > "$tmp/baseline.h"
g++ -std=c++17 -O2 -fPIC -shared framewarp/live/engine.cpp -o "$tmp/engine.so"
g++ -std=c++17 -O2 -I"$tmp" -Iframewarp/live framewarp/live/compare.cpp -o "$tmp/compare" -ldl
"$tmp/compare" "$tmp/engine.so"
```

This compares pacing and smoothing with the pre-Phase 8 production baseline over 100,000 synthetic pictures. Experiments may intentionally change these outputs. Hardware validation still needs a running game. Check a static scene, pan, stop, reload and restore under 4× and 6×. Verify the commit in Development and compare timing captures. The active and previous shadow DLLs may remain after exit. With the game closed, only the numbered FrameWarpEngine shadow copies can be removed. Keep FrameWarpEngine.dll.
