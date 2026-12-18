# Universal FrameWarp + MFG preview

Use only in offline single-player games. Install current ReShade 6.x with full add-on support (API 20), enable D3D12 DLSS Super Resolution and select borderless mode. Place reflex2warp.addon64 and reflex2warp_input.exe alongside the game executable. Back up any existing Reflex2Warp.ini and original binaries first. This replaces the upstream add-on and shares its INI. Run only one Frame Warp implementation. Supply NVIDIA's nvngx_latewarp.dll separately beside nvngx_dlss.dll before starting the game. See the included upstream README for details.

## MFG Unlock

Use the MFG Unlock tab in ReShade. Enable DLSS Frame Generation in the game and leave the multiplier under game control for the benchmark. For a game with only an on/off switch, choose a fixed multiplier from 2× through 6× in the tab. Dynamic MFG takes priority over fixed settings and needs a compatible Streamline runtime and driver. Turn Dynamic off before comparing fixed multipliers. Keep Frame Warp disabled for an MFG-only test. For a Frame Warp-only test leave game FG off.

The settings live in the RenoDX.MFGUnlock section of ReShade.ini. ForceMultiplier=0 follows the game. DynamicMFG=0 disables dynamic selection. DynamicTargetFPS sets the requested output rate in dynamic mode. Leave the external MFG/version.dll loader off and remove any duplicate MFG Unlock add-on before testing. The input helper only supplies mouse input.

This build uses the public DLSS-G source. It excludes XeMFG and private kernel tables. The public fallback may differ in image quality from the upstream package. Check actual generated-frame counts and inspect fast motion for duplicates and artifacts.

## Frame Warp

Choose In the game's frames. Start with FG 2x, 100% and Auto. Try 70% if turns overshoot, then a 4 ms cap if needed. Repeat at 4x if supported. The displayed value is a target, never a measurement of latency saved. Check HUD, movement, bright edges and frame pacing with HDR on. Disable Frame Warp in the panel for comparison. Close the game and remove both files to uninstall.

## Fresh mouse sampling (FG)

In the Frame Warp panel, select **In the game's frames**, enable FG support and keep **Fresh mouse sampling (FG)** enabled (now on by default; persists as `FGFreshMouse` in `Reflex2Warp.ini` and stays on under **Reset FG timing**). Keep camera following and Reflex markers enabled. Turn the camera with the mouse for automatic sensitivity measurement or set sensitivity manually.

The add-on matches the input marker to the rendered Streamline camera. For each picture it computes the remaining rotation to that camera and adds the new mouse counts since the marker. It replaces the predicted rotation and applies a smooth $C^1$ radial soft-knee rotation limit (up to 4.5% edge budget for first-person rotation-only warps with edge blur enabled) so fast flicks never hit a hard clipping wall. The FG lead controls continue to govern the ordinary prediction path. A missing camera match, stale timestamp, uncalibrated automatic yaw or inactive mouse leaves the standard path in place. Direct NGX games without a matching Streamline camera use the standard path too.

This experimental setting targets raw mouse look. Turn it off if smoothing, acceleration or variable sensitivity causes overshoot. Only use in offline single-player games.

Four independent switches live under Fresh mouse sampling (all default on):

* **Foreground 1000 Hz mouse (GameInput)** (`FGForegroundMouse`): Reads raw cumulative mouse deltas inside the foreground game process via dynamically loaded Windows `GameInput` (`GameInput.dll` / `GameInputRedist.dll`, v0 ABI) without touching `RegisterRawInputDevices`. This bypasses the Windows 11 22H2+ (KB5028185) 125 Hz (8 ms) throttling applied to background `RIDEV_INPUTSINK` listeners such as `reflex2warp_input.exe`, restoring full native 1000 Hz–8000 Hz packet arrival with microsecond hardware timestamps and eliminating ~8 ms of mouse/marker desync. If GameInput is unavailable or stops delivering foreground events, the client seamlessly falls back to `reflex2warp_input.exe` with zero accumulator jump. Both the top-level **Status** section and **Advanced → Details** show the active input source and live measured Hz.
* **Causal virtual aim clock** (`FGAimClock`): Advances a causal virtual aim timestamp at the smoothed display picture cadence and samples packet-edge interpolated mouse history (`camera::mouse_at_f`, shrinking automatically to a ~1 ms cushion at 1000 Hz or ~8 ms on 125 Hz fallback). Small marker-to-camera discrepancies across real frame boundaries are continuously absorbed into a soft-clamped bias at all turning speeds. Disable for unfiltered live fresh rotation.
* **Burst present pacing (FG)** (`FGBurstPace`): Submits slot `0` immediately (zero added latency) and paces burst-submitted slots `1..N-1` at 92% of the smoothed picture period right before final fresh mouse sampling and GPU submission. On GPUs without Hardware Flip Metering (such as unlocked RTX 40-series MFG), this prevents DXGI `FLIP_DISCARD` frame drops and burst-and-hold judder; on HFM systems where slots already arrive paced, it is a zero-wait no-op.
* **Subpixel rotation** (`FGSubpixel`): Uses the final submitted camera matrix to sample the scene (including HUD-separated `in.hudless` pictures with the HUD layer composited on top) via an anti-ringed 5-tap Catmull-Rom filter in the existing output pass, eliminating integer-pixel crawl and bilinear sharpness pulsing with zero added latency. With a matching first-person Fresh sample, translation is left to the game so camera bob does not disable filtering on generated pictures.

The in-game command-list ring is also expanded to 8 slots so 4×–6× MFG bursts do not stall on GPU fences.

## Design

* [JeanueOW](https://github.com/JeanueOW/reflex2warp/tree/0108301dee0c2bd22b558ed5398cdd1512f062fd) supplies camera matching, depth, HUD protection, presentation and FG cadence checks. New configurations default to in-game presentation.
* [chasmlol](https://github.com/chasmlol/reflex2-framewarp-reshade/tree/d102837cb6f0e0f68f7aacf0ce49b64b58a12385) varies prediction by camera profile in Cyberpunk. Here a universal percentage scales the validated picture interval without game offsets.
* [MFG Unlock](https://github.com/mavismmg/MFGAdaUnlock-RenoDx/tree/fd738a9c549d570783812e6842df7212c0a2185e/docs/framewarp.md) limits camera lead in milliseconds. This implementation caps the scaled interval for both real and generated pictures in an FG group. The public MFG Unlock source also supplies the multiplier controls, DLSS-G integration and Streamline interception. Its experimental warp path is disabled. Streamline observations are forwarded to Reflex2Warp before the original function runs.

## Build

Follow `.github/workflows/framewarp.yml` on Windows x64. It pins the three repositories, runs `apply.py` and `integrate_mfg.py` from the Reflex2Warp checkout, builds the MFG object, links it into `reflex2warp.addon64` and runs the timing and upstream checks. See `LICENSE`, `LICENSE-MFG.txt`, `LICENSE-Detours.md` and `THIRD_PARTY_NOTICES.md` in the distribution.

## Five-second present trace

Use In the game's frames. Close the ReShade panel, then press `Ctrl+F7` while the game is in the foreground. Pan slowly across a high contrast edge, then reverse. Wait six seconds before leaving the game. A timestamped `FrameWarp-*.csv` is saved beside the add-on. Capture ends early on focus loss, a change to Own presentation or after 4096 rows. `ReShade.log` reports the filename. The standard shortcut records no image, keyboard history, absolute cursor coordinates or automatic upload. The CSV contains relative mouse motion, camera orientation, `aim_clock`, `aim_ms`, `burst_pace`, `fg_mouse`, `mouse_src` (`1` = GameInput foreground, `0` = helper), and `mouse_hz`.

Each row starts at ReShade present. Times use the same local QPC origin in milliseconds. `-99999` indicates missing time. The frame generation slot starts at zero. Generated is inferred from cadence, with `-1` for unknown. Reported distinguishes a reported group size from an estimate. DXGI `last_present_id` and `displayed_id` are separate observations at `finish_present`. Use only with successful `count_hr` and `stats_hr` respectively.

Angles are in radians. Mouse counts are relative to the start, sampled at the fresh read if available and otherwise at callback entry. For adjacent fresh rows with valid steps, estimated displayed yaw delta = `step_yaw + warp_yaw - previous warp_yaw`. Compare with the difference in `mouse_x` times `yaw_per_count`. Analogous for pitch.

**Ctrl+Shift+F7** also captures a small patch of scenery directly on the game's command list (`before_green` and `after_green`, 128×16 samples each encoded as row-major hexadecimal bytes). Supported formats are RGB10A2, RGBA8, BGRA8 and RGBA16F.

