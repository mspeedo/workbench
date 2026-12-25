# Universal FrameWarp + MFG
## Direct depth experiment
Leave **Direct depth (no snapshot)** enabled and click **Start live depth**. Stop and save ReShade.log. For the previous snapshot baseline, uncheck the option before starting another run. This diagnostic keeps the silhouette replay for comparison only. Live protection stays unchanged.

DirectDepth runs at command list close, after the last matched draw. It skips changed or unsupported depth resources. It reduces the native reverse-Z interior to two words and reads them only after the producer fence completes. The matched camera converts the maximum distance for logging. A depth beyond 3 m rejects the sample. The GPU timer includes the depth transitions, UAV clear and reduction. It excludes the 8-byte diagnostic readback, reference work and CPU time. Check valid frames and timing together. If no valid results appear, use the log counters to investigate.

## Depth validation build
**MarginCheck** evaluates 0, 1, 2 and 5 cm in one recording without changing protection. Set Near Exclusion to 1.50 m and border to zero. The test compares the independent native-only depth estimate with the unrounded combined reference, before and after the slider limit. An equal cutoff fails the strict depth test. Negative errors indicate underestimation. Pixel statistics use matched interior samples, while cutoff statistics count paired frames. Check invalid frame counts before drawing conclusions.

Click **Start live depth** in Cyberpunk enhancements. Compare hip fire, ADS, reloads and a long gun or suppressor. Try a nearby wall and distant scenery. **Log checkpoint** saves running totals. **Stop live depth** writes the final DepthCheck summary to ReShade.log. Start again for separate runs.

The native candidate tests [0.9,1] and erodes one pixel at render resolution. It reads distance from the converted depth nearest each native pixel centre. The reference measures individual gun and hand interiors and uses the larger maximum. Both report centimetre bins up to 3 m, independent of slider and border. Only pairs with valid readings for both reference parts are scored. A negative delta means less coverage in depth. Validation does not change protection.

DepthCheck reports absolute error, p95, signed outliers beyond 2 cm, missing inputs and worst frame tokens. GPU timestamps cover the native depth copy with transitions and the candidate reduction. Their sum excludes reference replay, diagnostic reads, CPU costs and queue scheduling. Timing p95 bins saturate at 1 ms. Snapshots require one complete recording layer and the expected draw count. Up to seven depth copies can be resident. Raw remap checks run every eighth token when the native and Streamline dimensions match. They compare 10*(native-0.9) to the raw tag on matching labeled interior pixels. The remap is experimental and never controls protection.

## Native and Streamline depth range test
Under Cyberpunk enhancements choose **Start live depth**. Leave one gun visible for five valid comparison samples, then keep the same session running through ADS, reloads, walls, NPCs and weapon changes. Restart to train a new range. Range histograms sample every eighth token. The native candidate runs on each available matched token. Live depth continues independently. Neither affects protection.

Native copies the depth plane of the D32S8 attachment after a predicted last gun or hand draw. A changed count, multiple recording layers or unsupported attachment skips native scoring. This describes the buffer at that point, before later passes may fill the world. Streamline samples the unconverted depth tag using the matching frame index, including the addon's camera-inferred tags. Both use the replayed gun and hand silhouette as a reference. Only frames with at least 256 labeled pixels enter the test.

The fixed range is [0.9,1]. Fit selects the single interval minimizing false positives plus missed pixels over the first five samples and then freezes it. Bin widths are 0.001 below 0.9 and 0.0001 above it. Precision and recall accumulate only on subsequent frames. Precision measures how much of the selected area belongs to the reference. Recall measures how much of the reference is selected. Last counts describe the latest validation frame. DepthRange lines in ReShade.log contain cumulative results. A high score is specific to the tested scenes and capture timing.

## Live gun and hand depth diagnostic for Cyberpunk 2077
Enable FrameWarp, Cyberpunk enhancements, depth and indexed FG in game presentation mode. Click **Start live depth** in Cyberpunk enhancements. Measurements keep running until **Stop live depth**, even with the settings closed. Use **Show live readings in game** to hide or show the overlay. Aim down sights and compare with hip fire. This adds draw replay, compute and asynchronous readback during capture. Protection and saved settings remain unchanged.

Each row shows current interior maximum in centimetre bins and a rolling median over up to 15 valid samples. Combined is the larger current maximum when both are available. Missing or unreliable readings display --. Only exact depth tokens and up to three complete layers are accepted. Invalid depths and distances over 3 m are excluded. Fewer than 256 valid interior pixels or more than 5% overflow relative to those pixels invalidates that part. Thin features may be omitted by one-texel erosion.

Z is the active base cutoff. Outside counts valid hand interior pixels outside the base rectangle. Deep counts those inside the rectangle at or beyond Z. Both counts precede border expansion. Use border zero when comparing to the green debug mask. If no base mask runs, both counts are unavailable.

Use only in offline single-player games. Install current ReShade 6.x with full add-on support (API 20), enable D3D12 DLSS Super Resolution and select borderless mode. Place `reflex2warp.addon64` alongside the game executable. Back up any existing `Reflex2Warp.ini` and original binaries first. This replaces the upstream add-on and shares its INI. Run only one Frame Warp implementation. Supply NVIDIA's `nvngx_latewarp.dll` separately beside `nvngx_dlss.dll` before starting the game. See the included upstream README for details.

Press **F8** while the game is in the foreground to toggle FrameWarp. This is the only addon shortcut. MFG remains independent.

## MFG Unlock

Use the MFG Unlock tab in ReShade. Enable DLSS Frame Generation in the game and leave the multiplier under game control for the benchmark. For a game with only an on/off switch, choose a fixed multiplier from 2× through 6× in the tab. Dynamic MFG takes priority over fixed settings and needs a compatible Streamline runtime and driver. Turn Dynamic off before comparing fixed multipliers. Keep Frame Warp disabled for an MFG-only test. For a Frame Warp-only test leave game FG off.

The settings live in the RenoDX.MFGUnlock section of ReShade.ini. ForceMultiplier=0 follows the game. DynamicMFG=0 disables dynamic selection. DynamicTargetFPS sets the requested output rate in dynamic mode. Leave the external MFG/version.dll loader off and remove any duplicate MFG Unlock add-on before testing.

This build uses the public DLSS-G source. It excludes XeMFG and private kernel tables. The public fallback may differ in image quality from the upstream package. Check actual generated-frame counts and inspect fast motion for duplicates and artifacts.

## Frame Warp

Choose In the game's frames. Start with FG 2x, 100% and Auto. Try 70% if turns overshoot, then a 4 ms cap if needed. Repeat at 4x if supported. The displayed value is a target, never a measurement of latency saved. Check HUD, movement, bright edges and frame pacing with HDR on. Disable Frame Warp in the panel for comparison. Close the game and remove `reflex2warp.addon64` to uninstall.

## Fresh mouse sampling (FG)

In the Frame Warp panel, select **In the game's frames**, enable FG support and keep **Fresh mouse sampling (FG)** enabled (now on by default; persists as `FGFreshMouse` in `Reflex2Warp.ini` and stays on under **Reset FG timing**). Keep camera following and Reflex markers enabled. Turn the camera with the mouse for automatic sensitivity measurement or set sensitivity manually.

Mouse input is captured purely in-process at native 1000+ Hz via dynamically loaded Windows `GameInput` (`GameInput.dll` / `GameInputRedist.dll`, v0 ABI) without touching `RegisterRawInputDevices` and without any external helper `.exe`. Both the top-level **Status** section and **Advanced → Details** show the active input status and live measured polling rate (Hz).

The add-on matches the input marker to the rendered Streamline camera. For each picture it computes the remaining rotation to that camera and adds the new mouse counts since the marker. It replaces the predicted rotation and applies a smooth $C^1$ radial soft-knee rotation limit (up to 4.5% edge budget for first-person rotation-only warps with edge blur enabled) so fast flicks never hit a hard clipping wall. The FG lead controls continue to govern the ordinary prediction path. A missing camera match, stale timestamp, uncalibrated automatic yaw or inactive mouse leaves the standard path in place. Direct NGX games without a matching Streamline camera use the standard path too.

This experimental setting targets raw mouse look. Turn it off if smoothing, acceleration or variable sensitivity causes overshoot. Only use in offline single-player games.

Three independent switches live under Fresh mouse sampling (all default on):

* **Mouse smoothing** (`FGAimClock`) interpolates mouse history at a steady cadence and smooths small differences between mouse movement and camera updates. The existing on/off setting carries over. Disable for live mouse counts.
* **Max smoothing delay** (`FGMouseSmoothingMaxMs`, 1–40 ms, default 20 ms) limits the age of the requested mouse sample during startup, restarts and continuous motion. The clock can use less history. A smaller buffer can make bursts less smooth. This setting excludes rendering and display latency. Reset FG timing and the Cyberpunk preset both restore 20 ms.
* **Burst present pacing (FG)** (`FGBurstPace`): Submits slot `0` immediately (zero added latency) and paces burst-submitted slots `1..N-1` at 90% of the smoothed picture period right before final fresh mouse sampling and GPU submission. On GPUs without Hardware Flip Metering (such as unlocked RTX 40-series MFG), this prevents DXGI `FLIP_DISCARD` frame drops and burst-and-hold judder; on HFM systems where slots already arrive paced, it is a zero-wait no-op.
* **Subpixel rotation** (`FGSubpixel`): Uses the final submitted camera matrix to sample the scene (including HUD-separated `in.hudless` pictures with the HUD layer composited on top) via an anti-ringed 5-tap Catmull-Rom filter in the existing output pass, eliminating integer-pixel crawl and bilinear sharpness pulsing with zero added latency. With a matching first-person Fresh sample, translation is left to the game so camera bob does not disable filtering on generated pictures.

The in-game command-list ring is also expanded to 8 slots so 4×–6× MFG bursts do not stall on GPU fences.

## Design

* [JeanueOW](https://github.com/JeanueOW/reflex2warp/tree/0108301dee0c2bd22b558ed5398cdd1512f062fd) supplies camera matching, depth, HUD protection, presentation and FG cadence checks. New configurations default to in-game presentation.
* [chasmlol](https://github.com/chasmlol/reflex2-framewarp-reshade/tree/d102837cb6f0e0f68f7aacf0ce49b64b58a12385) varies prediction by camera profile in Cyberpunk. Here a universal percentage scales the validated picture interval without game offsets.
* [MFG Unlock](https://github.com/mavismmg/MFGAdaUnlock-RenoDx/tree/fd738a9c549d570783812e6842df7212c0a2185e/docs/framewarp.md) limits camera lead in milliseconds. This implementation caps the scaled interval for both real and generated pictures in an FG group. The public MFG Unlock source also supplies the multiplier controls, DLSS-G integration and Streamline interception. Its experimental warp path is disabled. Streamline observations are forwarded to Reflex2Warp before the original function runs.

## Build

Follow `.github/workflows/framewarp.yml` on Windows x64. It pins the three repositories, runs `apply.py` and `integrate_mfg.py` from the Reflex2Warp checkout, builds the MFG object, links it into `reflex2warp.addon64` and runs the timing and upstream checks. See `LICENSE`, `LICENSE-MFG.txt`, `LICENSE-Detours.md` and `THIRD_PARTY_NOTICES.md` in the distribution.

## Present trace

Use In the game's frames. Click **Record frame timing in 4s** and close the ReShade panel. Recording starts after four seconds. Pan slowly across a high contrast edge, then reverse. Wait six seconds before leaving the game. A timestamped `FrameWarp-*.csv` is saved beside the add-on. Capture ends early on focus loss, a change to Own presentation or after 4096 rows. `ReShade.log` reports the filename. The standard timing capture records no image, keyboard history, absolute cursor coordinates or automatic upload. The CSV contains relative mouse motion, camera orientation, `aim_clock`, `aim_ms`, `burst_pace`, and `mouse_hz`.

**Record 60s diagnostic session in 4s** extends timing capture to 60 seconds or 24,576 rows. **Record 60s diagnostic + GPU timings in 4s** also issues four D3D12 timestamps and a resolve per submitted list. Both omit pixels. Start with standard diagnostics for pacing. Compare GPU captures under the same conditions. CSV formatting and saving run on the present thread after capture and can hitch.

- The optional GPU intervals cover common preparation, HUD composition including marker work, and remaining warp and blit commands. These intervals include any GPU bubbles or preemption. They exclude earlier native capture work and cannot isolate a single shader or measure input-to-display latency. Readback uses normal slot reuse with no extra fence wait. Missing GPU data, including the final in-flight slots, is −1.
- `slot_wait_ms` measures CPU wait for slot reuse (−1 on wait failure). `pace_wait_ms` covers the pacing loop including sleep and spin. `pace_overrun_ms` is the signed time from deadline to flush start. `flush_ms` times the ReShade flush (−1 if skipped).
- On fresh rows, `aim_source` distinguishes covered history, current input, missing-history fallback and rejected rotation. `aim_ms` is the requested history time. `packet_ms` is the latest packet timestamp in the final snapshot and can predate capture.
- `cp_menu_passthrough=1` marks a Cyberpunk menu frame left to the game. The add-on skips its command list, so submission and GPU timings are absent. Three consecutive advancing single-picture tokens with no new interpolation and an unchanged captured HUD allow early handover. This leaves the global FG inactivity timeout unchanged.
- `hud_serial` and `hud_previous` compare the candidate capture (zero if absent) with the previously committed HUD. Check readiness, epoch, exact match, hold and marker misses alongside composition. Holds are expected on generated pictures. `hud_fallback` means the fallback is available. These CPU decisions cannot confirm final pixel visibility.

Each row starts at ReShade present. Times use the same local QPC origin in milliseconds. `-99999` indicates missing time. The frame generation slot starts at zero. Generated is inferred from cadence, with `-1` for unknown. Reported distinguishes a reported group size from an estimate. DXGI `last_present_id` and `displayed_id` are separate observations at `finish_present`. Use only with successful `count_hr` and `stats_hr` respectively.

Angles are in radians. Mouse counts are relative to the start, sampled at the fresh read if available and otherwise at callback entry. For adjacent fresh rows with valid steps, estimated displayed yaw delta = `step_yaw + warp_yaw - previous warp_yaw`. Compare with the difference in `mouse_x` times `yaw_per_count`. Analogous for pitch.

**Record timing + pixel strips in 4s** also captures a small patch of scenery directly on the game's command list (`before_green` and `after_green`, 128×16 samples each encoded as row-major hexadecimal bytes). Supported formats are RGB10A2, RGBA8, BGRA8 and RGBA16F.


## Cyberpunk 2077 enhancements

Under **Game-specific**, enable **Cyberpunk 2077 enhancements** (`Cyberpunk2077HUD`, default off) for Cyberpunk 2077. All engine hooks are gated to `Cyberpunk2077.exe` with zero hooks or overhead in other games. Engine signatures and native 2.51 camera tracking are adapted from [chasmlol/reflex2-framewarp-reshade](https://github.com/chasmlol/reflex2-framewarp-reshade) (MIT License).

Native hooks require a verified executable profile. On an unknown build, the addon logs the PE timestamp, image size and signature candidates once when enhancements are enabled. Draw Ahead, weapon plane correction, live look, camera tracking and world marker capture stay off. Generic FrameWarp, MFG, HDR HUD composition and shader-based reticle matching remain independent.

* **Draw Ahead** (`CyberpunkDrawAhead`, `0%–150%`, default `1.00` = `100%`): Rotates Cyberpunk's world render camera ahead before rendering using live 1000 Hz mouse counts and short-window velocity, so the engine itself renders the turn ahead. The applied lead is matched against Streamline constants and cancelled identically in Fresh Mouse Sampling, `mouse_view`, and `camera::step()`, shrinking Latewarp's remaining warp and dramatically reducing disocclusion blur behind the gun and at screen edges with zero double-rotation or sudden-stop overshoot.
* **Keep weapon steady during Draw Ahead** (`CyberpunkGunStill`, default on): Restores REDengine's weapon rendering planes (`ERenderingPlane` cameras 2 and 3) back to the un-predicted game rotation while the world renders ahead, keeping the first-person weapon and arms rock-steady.
* **Live look & ADS zoom sensitivity** (`CyberpunkNativeLook`, default on): Reads exact per-count sensitivity and live ADS zoom directly from Cyberpunk's look code so hip-fire and zoomed aim stay calibrated immediately without waiting for multi-frame camera stretches.
* **Native 2.51 camera mode tracking**: On Cyberpunk 2077 PC 2.51, tracks First Person, Third Person, Driving, and Transition cameras so Draw Ahead pauses cleanly during cutscenes/transitions and orbits third-person/vehicle cameras around their anchor (falls back to First Person if the tracker fails validation on a supported build).
* **World marker fix** (`CyberpunkWorldMarkerFix`, default on) tracks world icons, distances, projected NPC nameplates, damage numbers and overhead chatter on Cyberpunk 2077 PC 2.51 with HDR10, frame generation and in-game presentation. Real HUD N uses fresh ink geometry and its camera from token N−1 only. With unchanged ownership, a previously marked HUD can be held through two new captures missing marker geometry. The add-on cleans generated copies and redraws markers after Latewarp. Vehicle pause clears stale captures on resume. Widget ownership changes leave the captured marker layer attached to its HUD until replacement or reset. The next capture discards old stationary HUD history and marker priorities when ownership changes. Damage and chatter use up to 64 of 256 regions and yield to icons and nameplates. Text bounds are approximate, especially for long lines. After 64 caught marker faults within one second, capture retries after 1.5 seconds and then 5 seconds. A third burst triggers a safety stop until you toggle the fix off and on. A minute of uninterrupted operation restores the retry budget. It checks the executable and hook signatures before installation. Turn off and restart to skip installation entirely.
* **Reproject clean scene under HUD** (`CyberpunkCleanHUD`, default on) uses camera rotation to align the last real HUDless scene with the generated view behind translucent HUD pixels. On Cyberpunk HDR10, pixels covered by the first-person near-exclusion mask keep the ordinary generated-frame reconstruction. Rotated samples touching the weapon also use that fallback. This leaves marker cleanup independent. Independently moving objects can still differ from the generated scene.
* **Cyberpunk HDR10** uses the FP16 HUDless scene directly as PQ (mode 0) when enhancements are enabled in Cyberpunk2077.exe. This skips encoding discovery and its mode readback. Generic FP16 matching still uses automatic discovery. The separate HUD coverage measurement remains active.
* **Static HUD contour reduction** (`CyberpunkHUDContours`, default 85%) limits high-contrast edges caused by approximate HUD opacity. Lower values retain more background motion. At 100%, covered pixels show the real-frame image and scenery behind translucent panels may lag. Both HUD settings use the existing HDR10 composition passes without DXIL modification.
* **Apply recommended Cyberpunk 2077 settings** button: One-click preset under **Game-specific → Cyberpunk 2077 enhancements** that sets every option to the recommended Cyberpunk 2077 HDR10 + MFG configuration (including Draw Ahead `100%`, Fresh mouse sampling on and Mouse smoothing on (20 ms maximum delay)), turns OFF generic HUD/weapon switches overridden by the Cyberpunk fixes (avoiding generic HUD scan overhead), and immediately saves `Reflex2Warp.ini`.

For a quick verification, enable **Advanced → Debug → Tint the HUD (magenta)**, then turn debug off. The **Game-specific → Cyberpunk 2077** section displays live engine hook status, camera mode, reach latency, and stabilized weapon frame count.

When enabled, Cyberpunk depth recovery can use a camera sample up to 10 ms old for unindexed depth tags. Explicit game tags take priority. Inferred tags require a matching camera timestamp and frame index and stay within their MFG group. The extended DLSS fallback window requires a matched camera and the active Cyberpunk fix. With Cyberpunk enhancements enabled, **First-person near exclusion** caps the base mask depth for both dynamic bounds and static fallback. **Near exclusion border** expands that mask by 0–8 output pixels, including across depth discontinuities. Set it to zero for a strict depth cutoff. Dynamic weapon bounds can shorten the range for a smaller weapon. The recommended preset uses 1.50 units and an 8 pixel border. A wall within the limit can still be protected. Lowering the limit too far can leave a muzzle or suppressor unprotected.


**Reticle fix** is on by default inside Cyberpunk 2077 enhancements. Use HDR10, MFG and in-game presentation. At high zoom, Reticle fix automatically accepts full-screen HUD coverage on the matching real frame and its generated frames. Per-pixel transparency stays active. Turning Reticle fix off restores the normal coverage limit.

The addon captures compatible direct draws for six Cyberpunk 2.51 pixel shaders. It prepares sparse tiles before Latewarp and reuses them on generated frames. The world stays free to move behind the optic.

| Layer | Original shader | Additional variants from the 2.51 cache |
| --- | --- | --- |
| Reticle | `2bc195f5914f892b` | `03e43535a2ca72c0` |
| Skinned glass | `4e06662ffd634267` | `fa8298f841c60fcb`, `a88f2632731fc3a9`, `a057acdaca3e1533` |

The original reticle requires output resolution. The discard variant can also use a smaller target with the same aspect ratio. Each layer accepts one target size per frame. Incompatible draws remain native. Static glass meshes and physical `glass_scope` draws are excluded. Coverage depends on the shaders used by each optic.

**Reticle brightness** controls both reticle and sight-glass emission in the nonlinear HDR blend. It defaults to 300 nits for unit white over black and ranges from 0 to 2000. Actual luminance depends on shader output. The captured layer preserves coverage if any contributing draw uses non-additive blending. The preset resets it to 300. The setting persists as `CyberpunkReticleNits`.

Turning the checkbox off stops new captures and reticle composition. Submitted resources retire behind the presentation fence. ReShade callback registration stays fixed while rendering threads are active. Restart with `CyberpunkReticleFix=0` saved to skip all reticle callbacks and shader identification. After such a launch, enabling the checkbox requires one restart. The overlay displays the applicable restart hint. The production addon has no D3D12 recorder or shader browser.

**Known limitations** — Other objects sharing the two shaders may be stabilized. Unsupported transparent reticles can move relative to the weapon because they lack near depth. Scenery visible through the optic stays free to warp. Marker bounds and distance label extents are approximate. Overlaps with other HUD elements can affect separation.
## Black side bars

In Advanced > Frame generation and artefacts, choose Black side bars. Off is the default. Manual sets the same pixel width on both sides. Auto estimates the maximum horizontal exposure for FG rotation using the field of view, output aspect ratio and angle limits. It rounds up in eight-pixel steps and leaves two pixels for filtering. It does not follow individual mouse movements. Changes in FOV, resolution or warp settings may change Auto width. Manual stays fixed, subject to the 25% per-side safety cap. With edge blur off, manual bars enable the wider horizontal turn limit only when their width covers the automatic estimate. Bars alone never raise the vertical turn limit.

The addon clears the strips to opaque black and restricts the final draw to the center without rescaling. HUD pixels under the bars are hidden. The bars apply while FrameWarp is presenting and can disappear when paused or in menus. They do not address top/bottom artifacts, translation, or all non-FG warps. Use Manual if necessary. INI keys are SideBars (0 off, 1 manual, 2 auto) and SideBarPixels (default 160 per side).

### World marker trace

The optional CSV records collection state in `wm_active`. The last CPU stage
in `wm_stage` is 0 outside the path, 1 awaiting capture, 2 seeking geometry,
3 filtering regions, 4 preparing a texture, 5 checking continuity or 6 ready
to redraw. `wm_flags` includes 256 for the split. `wm_result` reports native,
rotation or cached projection, a later flag clear, or the failed gate (including
color, mask, sequence, pose or either matrix). At stages 5 and 6,
`wm_owner_changed=1` means live widget ownership changed since capture.
Check for stage 6 and flag 256 on those rows. Compare marker, color
and mask tokens when the layer is valid. `wm_retained_boxes` includes reused
boxes, while `wm_list` indicates a successful list lookup. A GPU coverage check can still reject the draw.
On real capture attempts `wm_source` identifies the selected ink token,
`wm_regions` and `wm_boxes` count inputs and copy boxes, and `wm_available`
uses bits 1, 2, 4 and 8 for offsets −1, 0, −2 and +1. Only −1 is eligible.

### Supporting a new Cyberpunk executable

Start with the CP2077 entries in ReShade.log. Check each candidate against the new executable, including function prototypes, object layouts, camera vtable targets and both ink tables. Add the verified fingerprint and addresses to `cp_profile.h` and register the profile in `lookup`. Reuse `abi251` only for compatible layouts. Verify reticle shader IDs separately if the game changes its shaders.

On a recognized build the addon checks the expected addresses first. Only the four long camera and look signatures can relocate automatically, and only on a unique match without a detected entry jump. Vehicle and marker hooks require exact addresses. Validate fast turns with markers entering view, static HUD overlap, ADS, vehicle entry and exit, and switching FrameWarp back on with MFG running.
