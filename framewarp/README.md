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

The add-on matches the input marker to the rendered Streamline camera. For each picture it computes the remaining rotation to that camera and adds the new mouse counts since the marker. It replaces the predicted rotation and keeps the motion and correction limits. The FG lead controls continue to govern the ordinary prediction path. See Subpixel rotation below for translation behavior. A missing camera match, stale timestamp, uncalibrated automatic yaw or inactive mouse leaves the standard path in place. Direct NGX games without a matching Streamline camera use the standard path too. The status under the switch indicates use on the last picture.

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


**Continuous pan pacing** (FGPanPacing, default on) operates under Fine aim correction. With Joint axis pacing disabled, during tight groups of submissions, a continuing pan follows the interpolated camera motion. The addon subtracts the remaining camera turn from the raw correction and adjusts the previous lead by 12% of the difference, capped at 30% of one camera step per picture. When the game catches up with no new packet, it releases up to 60% per step. This can reduce lead during acceleration and leave some residual movement on stopping. Opposite input and stationary starts keep their previous handling. For more widely spaced submissions the previous slow and fast pan rules remain in use. Toggle Continuous pan pacing for comparison with both pacing corrections disabled.

## Five-second present trace

Use In the game's frames. Close the ReShade panel, then press Ctrl+F7 while the game is in the foreground. Pan slowly across a high contrast edge, then reverse. Wait six seconds before leaving the game. A timestamped FrameWarp-*.csv is saved beside the add-on. Capture ends early on focus loss, a change to Own presentation or after 4096 rows. ReShade.log reports the filename. The standard shortcut records no image, keyboard history, absolute cursor coordinates or automatic upload. The CSV contains relative mouse motion and camera orientation.

Each row starts at ReShade present. Times use the same local QPC origin in milliseconds. -99999 indicates missing time. The frame generation slot starts at zero. Generated is inferred from cadence, with -1 for unknown. Reported distinguishes a reported group size from an estimate. DXGI last_present_id and displayed_id are separate observations at finish_present. Use only with successful count_hr and stats_hr respectively. A displayed ID may lag, repeat or skip. Sync time describes a refresh reference. Neither the callbacks nor DXGI guarantee a physical scanout record for every generated picture.

Angles are in radians. Mouse counts are relative to the start, sampled at the fresh read if available and otherwise at callback entry. For adjacent fresh rows with valid steps, estimated displayed yaw delta = step_yaw + warp_yaw - previous warp_yaw. Compare with the difference in mouse_x times yaw_per_count. Analogous for pitch. Late latch marks a matrix that may change after submission. Route numbers follow WarpRoute in warp.h, with 0 for clean and -1 for no route. Look for route changes, missing indices and losses of fresh input around jumps.

Marker correction (FGMarkerCorrection) starts off under Fine aim correction. It compensates for small differences between the change in game camera and the counts consumed at a marker, independently per axis. Compare captures with just this option changed.

**Ctrl+Shift+F7** also captures a small patch of scenery directly on the game's command list. Aim so a stationary, detailed object crosses the center at 40% of screen height. The before_green and after_green CSV fields contain 128×16 samples each, encoded as row-major hexadecimal bytes. They represent the green channel of the incoming frame copy and the post-warp back buffer. Supported formats are RGB10A2, RGBA8, BGRA8 and RGBA16F (positive compressed half-float values). A missing pair is blank, including the last few frames still in flight. GPU copies can add overhead. This observes submitted image content independently of Desktop Duplication. Later composition, dropped frames and actual scanout remain outside the recording.

## Subpixel rotation

FGSubpixel defaults on under Fresh mouse sampling. For first-person rotations it uses the final submitted camera matrix to sample the scene (including HUD-separated `in.hudless` pictures with the HUD layer composited on top) via an anti-ringed 5-tap Catmull-Rom filter in the existing output pass, avoiding both integer-pixel crawl and bilinear sharpness pulsing. It adds no input delay buffer. The regular warp still handles edges, protected near/weapon masks, and third-person orbits. With a matching first-person Fresh sample, the addon leaves translation to the game and only warps rotation so camera bob does not disable filtering on generated pictures. Disable Subpixel rotation to restore translation prediction. The trace subpixel flag shows eligibility after the final input sample, with protected pixels and edges still handled by the regular path. Compare on and off with the same mouse settings. Keep Clean Warp off for this comparison.

## Joint axis pacing

FGVectorPacing defaults on under Continuous pan pacing. For closely grouped pictures the addon subtracts the camera rotation still scheduled in the group, limits the resulting target to the camera angle budget and changes the previous warp towards that target using a common weight for yaw and pitch. The weight increases with camera speed and on a reversal of the overall direction. Tiny movements from rest and widely spaced submissions retain the previous behavior. Fast reversals can lose some initial lead. Disable Joint axis pacing to compare with the previous independent-axis build.

## Trajectory pacing

FGTrajectory defaults on under Joint axis pacing. In closely grouped submissions it reconstructs the last camera step from the interpolated step and the actual change in submitted warp. Both axes carry that velocity into the current picture while tracking the bounded mouse lead. History resets after a discontinuity or fallback. This adds no frame queue, but the first input or a sudden reversal can feel softer. Turn off Trajectory pacing alone to restore the previous joint algorithm.

## Causal virtual aim clock & burst present pacing

FGAimClock defaults on under Fresh mouse sampling (with Steady pan, Fine aim, and Continuous pan pacing enabled). Instead of switching algorithms at a burst-share threshold or applying a second-order IIR filter to the warp angle, it advances a causal virtual aim timestamp at the smoothed picture cadence and samples packet-edge interpolated mouse history (`camera::mouse_at_f`, recording raw `WM_INPUT` arrival edges so 125 Hz–8000 Hz mice reconstruct as smooth ramps without staircase judder). Marker-to-camera boundary errors are continuously absorbed into a soft-clamped bias at all turning speeds, and rotation warps use a $C^1$ radial soft-knee limit (up to 4.5% edge budget for first-person rotation-only with edge blur enabled) to eliminate hard-wall velocity clipping. The in-game command-list ring is also expanded to 8 slots so 4×–6× MFG bursts do not stall on GPU fences.

**Burst present pacing (FG)** (`FGBurstPace`, default on) submits slot `0` immediately (zero added latency) and paces burst-submitted slots `1..N-1` at 92% of the smoothed picture period right before final fresh mouse sampling and GPU submission. On GPUs without Hardware Flip Metering (such as unlocked RTX 40-series MFG), this prevents 4 pictures from dumping inside ~2.3 ms (where DXGI `FLIP_DISCARD` drops ~20% of frames and alternates between fast clumps and 12–16 ms freezes) while sampling fresher live mouse input for slots `1..N-1`. Disable either toggle independently to compare in-game.

## Foreground 1000 Hz mouse capture (GameInput)

**Foreground 1000 Hz mouse (GameInput)** (`FGForegroundMouse`, default on) reads raw cumulative mouse deltas inside the foreground game process via dynamically loaded Windows `GameInput` (`GameInput.dll` / `GameInputRedist.dll`, v0 ABI) without touching `RegisterRawInputDevices`. This bypasses the Windows 11 22H2+ (KB5028185) 125 Hz (8 ms) throttling applied to background `RIDEV_INPUTSINK` listeners such as `reflex2warp_input.exe`, restoring full native 1000 Hz–8000 Hz packet arrival with microsecond hardware timestamps, eliminating ~8 ms of mouse/marker desync, and shrinking the aim-clock cushion automatically from ~8 ms down to ~1 ms. If GameInput is unavailable or stops delivering foreground events, the client seamlessly falls back to `reflex2warp_input.exe` with zero accumulator jump. The ReShade status line shows the active input source and live measured Hz, and `Ctrl+F7` traces record `mouse_src` (`1` = GameInput foreground, `0` = helper) and `mouse_hz`.
