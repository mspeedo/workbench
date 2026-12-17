# Universal FrameWarp preview

Use only in offline single-player games. Install current ReShade 6.x with full add-on support (API 20), enable D3D12 DLSS Super Resolution and select borderless mode. Place reflex2warp.addon64 and reflex2warp_input.exe alongside the game executable. Back up any existing Reflex2Warp.ini and original binaries first. This replaces the upstream add-on and shares its INI. Run only one Frame Warp implementation. Supply NVIDIA's nvngx_latewarp.dll separately beside nvngx_dlss.dll before starting the game. See the included upstream README for details.

Choose In the game's frames. Start with FG 2x, 100% and Auto. Try 70% if turns overshoot, then a 4 ms cap if needed. Repeat at 4x if supported. The displayed value is a target, never a measurement of latency saved. Check HUD, movement, bright edges and frame pacing with HDR on. Disable Frame Warp in the panel for comparison. Close the game and remove both files to uninstall.

## Design

* [JeanueOW](https://github.com/JeanueOW/reflex2warp/tree/0108301dee0c2bd22b558ed5398cdd1512f062fd) supplies camera matching, depth, HUD protection, presentation and FG cadence checks. New configurations default to in-game presentation.
* [chasmlol](https://github.com/chasmlol/reflex2-framewarp-reshade/tree/d102837cb6f0e0f68f7aacf0ce49b64b58a12385) varies prediction by camera profile in Cyberpunk. Here a universal percentage scales the validated picture interval without game offsets.
* [MFG Unlock](https://github.com/mavismmg/MFGAdaUnlock-RenoDx/tree/fd738a9c549d570783812e6842df7212c0a2185e/docs/framewarp.md) limits camera lead in milliseconds. This implementation caps the scaled interval for both real and generated pictures in an FG group. It does not unlock MFG or change frame pacing.

The last two are design references. Only JeanueOW code is included in the build. No changes to overlay timing or FG-off prediction. Existing camera cuts and missing pose checks run before prediction. The limit cannot extend the original horizon.

## Build

Clone JeanueOW/reflex2warp at 0108301dee0c2bd22b558ed5398cdd1512f062fd. From that clean repository run Python 3 on the absolute path to framewarp/apply.py once, then run build.bat --check with VS 2022 C++ tools. The workflow also runs test.cpp with the patched root on the include path. See LICENSE and THIRD_PARTY_NOTICES.md in the distribution.
