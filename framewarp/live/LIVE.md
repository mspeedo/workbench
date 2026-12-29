# FrameWarp live development, Phase 1

Use only offline in single-player games that permit add-ons. Exit once, back up your installation and remove the old reflex2warp.addon64 from ReShade discovery. Install FrameWarpHost.addon64 and FrameWarpEngine.dll together in a writable add-on folder. Keep your production INI and existing dependencies. Follow START-HERE.md for gameplay settings only. Do not load both hosts.

The host attempts a local load on first D3D12 startup. Check Development in the ReShade add-on settings for the active version and commit. Built-in means the host is using its compiled fallback. To test another trusted build replace FrameWarpEngine.dll beside the host, then click Reload engine. Restore previous engine swaps the two resident versions for this session. Replace the disk file too if you want to keep that version next launch. No mailbox, remote code loading or input simulation in this phase. A native DLL runs with the game's privileges. ABI validation does not authenticate code or contain crashes.

Reload covers FG lead, horizon, camera turn scale, mouse rotation, subpixel interpolation, smoothing, marker bias, radial limiting burst deadlines, HUD coverage, blit shader parameters, Cyberpunk weapon and hand projection, and the trace deadline overrun calculation. CPU state including pan history and burst timing stays in the host. The engine is synchronous, reentrant and stateless. Never keep borrowed pointers, start threads, register callbacks, allocate shared objects or submit GPU work from the DLL. Change the ABI version for incompatible contracts and restart with a matching host.

Hooks, input acquisition, device and swapchain, D3D12 command recording, fence retirement, shader bytecode, game hooks and presentation remain host code and require restart. The worker stages a unique DLL, validates the table and smoke-tests it before taking the exclusive gate. Older readers finish before publication. GPU commands reference only host-owned resources, so reload adds no GPU wait. Engine-only builds publish a DLL for an installed compatible host. Use a full build for first install.

## Verification

Run `framewarp\live\build.cmd` from the repository root in an x64 MSVC developer prompt with a clean live-tests directory. The C caller checks sizes and behavior. The Windows harness swaps two distinct algorithms, rejects bad tables and failed probes, carries pacing state across versions and reloads under concurrent readers. Full CI also runs production timing tests, MFG policy tests and the upstream frame, shader and composite checks.

For a separate Linux comparison, run the following from the repository root with production commit 7dbfda0 available locally.

```sh
tmp=$(mktemp -d)
git show 7dbfda0bbfdd351b0693b9f94229c84493e0593f:framewarp/fresh_mouse.h > "$tmp/baseline.h"
g++ -std=c++17 -O2 -fPIC -shared framewarp/live/engine.cpp -o "$tmp/engine.so"
g++ -std=c++17 -O2 -I"$tmp" -Iframewarp/live framewarp/live/compare.cpp -o "$tmp/compare" -ldl
"$tmp/compare" "$tmp/engine.so"
```

This checks deterministic production equivalence for the original engine. Experiments may intentionally change these outputs. Hardware validation still needs a running game. Check a static scene, pan, stop, reload and restore under 4× and 6×. Verify the commit in Development and compare timing captures. The active and previous shadow DLLs may remain after exit. With the game closed, only the numbered FrameWarpEngine shadow copies can be removed. Keep FrameWarpEngine.dll.
