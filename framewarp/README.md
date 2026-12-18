# Universal FrameWarp + MFG preview

Use only in offline single-player games. Install current ReShade 6.x with full add-on support (API 20), enable D3D12 DLSS Super Resolution and select borderless mode. Place reflex2warp.addon64 and reflex2warp_input.exe alongside the game executable. Back up any existing Reflex2Warp.ini and original binaries first. This replaces the upstream add-on and shares its INI. Run only one Frame Warp implementation. Supply NVIDIA's nvngx_latewarp.dll separately beside nvngx_dlss.dll before starting the game. See the included upstream README for details.

## MFG Unlock

Use the MFG Unlock tab in ReShade. Enable DLSS Frame Generation in the game and leave the multiplier under game control for the benchmark. For a game with only an on/off switch, choose a fixed multiplier from 2× through 6× in the tab. Dynamic MFG takes priority over fixed settings and needs a compatible Streamline runtime and driver. Turn Dynamic off before comparing fixed multipliers. Keep Frame Warp disabled for an MFG-only test. For a Frame Warp-only test leave game FG off.

The settings live in the RenoDX.MFGUnlock section of ReShade.ini. ForceMultiplier=0 follows the game. DynamicMFG=0 disables dynamic selection. DynamicTargetFPS sets the requested output rate in dynamic mode. Leave the external MFG/version.dll loader off and remove any duplicate MFG Unlock add-on before testing. The input helper only supplies mouse input.

This build uses the public DLSS-G source. It excludes XeMFG and private kernel tables. The public fallback may differ in image quality from the upstream package. Check actual generated-frame counts and inspect fast motion for duplicates and artifacts.

## Frame Warp

Choose In the game's frames. Start with FG 2x, 100% and Auto. Try 70% if turns overshoot, then a 4 ms cap if needed. Repeat at 4x if supported. The displayed value is a target, never a measurement of latency saved. Check HUD, movement, bright edges and frame pacing with HDR on. Disable Frame Warp in the panel for comparison. Close the game and remove both files to uninstall.

## Fresh mouse sampling (FG)

In the Frame Warp panel, select **In the game's frames**, enable FG support and check **Fresh mouse sampling (FG)**. The switch defaults off and persists as FGFreshMouse in Reflex2Warp.ini. Reset FG timing also turns it off. Keep camera following and Reflex markers enabled. Turn the camera with the mouse for automatic sensitivity measurement or set sensitivity manually.

The add-on matches the input marker to the rendered Streamline camera. For each picture it computes the remaining rotation to that camera and adds the new mouse counts since the marker. It replaces the predicted rotation and keeps the motion and correction limits. The FG lead controls continue to govern the ordinary prediction path and translation. A missing camera match, stale timestamp, uncalibrated automatic yaw or inactive mouse leaves the standard path in place. Direct NGX games without a matching Streamline camera use the standard path too. The status under the switch indicates use on the last picture.

This experimental setting targets raw mouse look. Turn it off if smoothing, acceleration or variable sensitivity causes overshoot. Only use in offline single-player games.

**Steady pan correction** is on by default when Fresh mouse sampling is enabled. It uses the turn between successive picture cameras to compensate for generated pictures submitted closer together than their expected display intervals. It keeps the latest mouse counts and adds a bounded forward correction only on axes with matching recent movement. There is no averaging of earlier corrections. It may overshoot when a turn stops abruptly. The INI key is FGSteadyPan.

**Fine aim correction** defaults on under Steady pan correction. It uses the helper’s last movement timestamp so a one-count nudge can activate fresh sampling. At low angular speeds it reduces forward prediction and reconciles small mismatches between the marker and camera gradually. It applies the new mouse delta immediately, including when reversing. Disable it for a direct comparison with the previous steady pan behavior. The INI key is FGFineAim.

Disable Steady pan correction to return to the previous Mouse stability slider. Set the slider to 0% for the original unfiltered input. Its saved value is preserved when switching modes.

## Design

* [JeanueOW](https://github.com/JeanueOW/reflex2warp/tree/0108301dee0c2bd22b558ed5398cdd1512f062fd) supplies camera matching, depth, HUD protection, presentation and FG cadence checks. New configurations default to in-game presentation.
* [chasmlol](https://github.com/chasmlol/reflex2-framewarp-reshade/tree/d102837cb6f0e0f68f7aacf0ce49b64b58a12385) varies prediction by camera profile in Cyberpunk. Here a universal percentage scales the validated picture interval without game offsets.
* [MFG Unlock](https://github.com/mavismmg/MFGAdaUnlock-RenoDx/tree/fd738a9c549d570783812e6842df7212c0a2185e/docs/framewarp.md) limits camera lead in milliseconds. This implementation caps the scaled interval for both real and generated pictures in an FG group. The public MFG Unlock source also supplies the multiplier controls, DLSS-G integration and Streamline interception. Its experimental warp path is disabled. Streamline observations are forwarded to Reflex2Warp before the original function runs.

## Build

Follow .github/workflows/framewarp.yml on Windows x64. It pins the three repositories, runs apply.py and integrate_mfg.py from the Reflex2Warp checkout, builds the MFG object, links it into reflex2warp.addon64 and runs the timing and upstream checks. See LICENSE, LICENSE-MFG.txt, LICENSE-Detours.md and THIRD_PARTY_NOTICES.md in the distribution.


**Continuous pan pacing** (FGPanPacing, default on) operates under Fine aim correction. During slow turns, when multiple pictures are submitted together, the addon shares available movement across the remaining pictures including the original. It estimates the change in displayed orientation from the interpolated camera step and the previous submitted warp. This trades some initial lead for smoother motion. Opposite input bypasses the split. When there is no further input, a picture can hold position. Faster pans use the existing limit on abrupt changes after three similar rendered strides. Toggle Continuous pan pacing for comparison with both pacing corrections disabled.

## Experimental fresh input on the independent presenter

Select Own presentation, enable FG support, camera following, Reflex markers and Fresh mouse sampling (FG). Use borderless mode. Clean warp Off allows an extra input read just before queue submission. Prefer can bind a fixed view earlier. A snapshot of each picture's marker and rotation travels with the picture. The presenter samples again even if the source picture repeats. Unusable markers, inactive input or unavailable calibration keep the normal presenter view. The existing in-game mode remains available and retains its separate controls.

In Bridge framewarp_test, enabled warp-mouse with framegen 2–6 automatically selects the presenter and disables Clean warp for measurement. Only this instrumented host can exercise marker sampling with a stationary mouse before calibration. The timing CSV records presenter submissions, with source generated flag and successful fresh path in column 11 when column 12 is zero. Column 9 is zero because no prediction interval is prescribed. Actual scanout and physical input latency require separate measurements.

The fresh FG presenter also paces submissions using the active monitor mode or a lower manual cap. The swap chain wait remains in effect. This bounds the average submission rate but cannot guarantee physical scanout timing.
