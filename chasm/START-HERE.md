# FrameWarp 0.6.0 with MFG Unlock (experimental x64 build)

For Cyberpunk 2077, offline single-player, ReShade 6.8.0 with full add-on support. This independent build combines [chasmlol FrameWarp](https://github.com/chasmlol/reflex2-framewarp-reshade/tree/d102837cb6f0e0f68f7aacf0ce49b64b58a12385) with the DLSS-G target of [MFGAdaUnlock](https://github.com/mavismmg/MFGAdaUnlock-RenoDx/tree/fd738a9c549d570783812e6842df7212c0a2185e). The second warp implementation is disabled.

1. Close the game. Back up FrameWarp.addon64 and ReShade.ini outside the game directory. Move reflex2warp.addon64 and any other FrameWarp or MFG Unlock add-on/loader outside that directory. Keep the existing ReShade and NVIDIA dependencies. For a first installation follow the upstream manual dependency instructions in FrameWarp.md.
2. Copy only FrameWarp.addon64 into Cyberpunk 2077\bin\x64. Re-running the upstream installer can replace this build.
3. Enable DLSS and DLSS Frame Generation in Cyberpunk. Open Home > Add-ons > Frame Warp and enable Frame generation. Keep your preferred Frame Warp timing and HUD settings.
4. Open the MFG Unlock panel. Use DLSS-G with Dynamic MFG off and choose 4x fixed for the initial test. Leave other optional features off. When MFG controls the multiplier the original slider is hidden. To return to the Frame Warp slider, disable Dynamic and set the MFG multiplier to game controlled.
5. If needed toggle the game's FG off/on or restart so it resubmits options. Check ReShade.log for the Frame Warp and MFG Unlock messages and compare measured output FPS against base FPS. The estimate in the panel is not a measurement. Actual support depends on the GPU, driver and runtime.
6. To roll back, close Cyberpunk and restore your original add-on and settings. Do not mix builds.
