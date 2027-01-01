# Universal FrameWarp + MFG

Use only in offline single-player games. Install current ReShade 6.x with full add-on support (API 20), enable D3D12 DLSS Super Resolution and select borderless mode. For this Phase 8 build, remove the old `reflex2warp.addon64` from ReShade discovery with the game closed. Install `FrameWarpHost.addon64` and `FrameWarpEngine.dll` together. See LIVE.md for optional development features. Back up any existing `Reflex2Warp.ini` and original binaries first. This replaces the upstream add-on and shares its INI. Run only one Frame Warp implementation. Supply NVIDIA's `nvngx_latewarp.dll` separately beside `nvngx_dlss.dll` before starting the game. See the included upstream README for details.

Press **F8** while the game is in the foreground to toggle FrameWarp. This is the only addon shortcut. MFG remains independent.

## Phase 8 installation and game adapters

Use the full **Universal-FrameWarp-MFG-x64** package for the first Phase 8 installation. Exit the game and replace the ABI 4 host, engine DLL and replay tool together. Update the optional bridge from the same package if you use it. A DLL-only reload from Phase 7 leaves the old recorder and host code in place. Existing gameplay toggles are unchanged. Open **Development** to check the active commit, reload, restore or check the reticle shader status. Keep generic pipeline capture off in Cyberpunk and STALKER 2. See LIVE.md for adapter development and compatibility.

## Feature tree and compatibility

Use the arrows to expand or collapse groups without changing any settings. A check mark shows the saved preference. When a parent is off, its children stay visible and greyed out. Hover over the control or status to see why. **Braking-aware prediction** belongs to **Draw Ahead** in both games. Vertical delay compensation and reticle protection remain independent. **Burst present pacing** also works independently of **Fresh mouse sampling**.

| Status | Meaning |
| --- | --- |
| No badge | The option can be configured. This does not guarantee a match on every frame. |
| Needs setup | Enable the parent or another prerequisite shown in the tooltip. |
| Detecting | The host is checking the game hooks. S.T.A.L.K.E.R. 2 starts this check on the first eligible Draw Ahead request. |
| Unavailable | The build, hook or active engine rules failed a compatibility check. Only affected features and their dependents are disabled. |
| Fallback | The feature can use an alternate path. Hover for details. |
| Waiting | A runtime condition or matching pipeline has yet to appear. The option remains editable. |
| Restart | Enable the switch and restart the game to register the callbacks. |

An engine reload refreshes adapter rules and rechecks cached pipelines when those rules change. Native hooks are installed once per game process. A game update that breaks a native hook may need an updated host and a restart. Seeing an eligible pipeline is evidence of a candidate only. A changed shader can remain undetected until tested in gameplay.

## Timing and replay

Use **In the game’s frames**, Fresh mouse sampling, Follow game camera and Reflex markers. The **Automatic per-axis delay** switch defaults off. The add-on still measures timing, so you can record a baseline without changing mouse compensation. Alternate short horizontal and vertical turns with stops and direction changes. Check the profile, MFG source and X/Y evidence counters under Fresh mouse sampling. Evidence counts informative real frames, capped at 255 for display.

Enable automatic delay to apply a learned one-real-frame reference independently for yaw and pitch. The latest mouse sample stays live. S.T.A.L.K.E.R. 2 enhancements keep manual pitch control even if the learned result differs. A missing reference falls back to the current marker. Stream changes, engine swaps and broken group sequences restart learning. Constant motion cannot identify delay. The estimator handles zero or one real frame and requires reliable camera and marker matches. It does not infer arbitrary fractional latency or discover new game hooks.

For replay, make a **new** diagnostic CSV as described below. Keep the matching replay executable with the build. From its folder run `FrameWarpReplay.exe FrameWarp-example.csv`, substituting your actual filename. Exit 0 means the recorded identity and timing decisions matched. Exit 1 reports mismatches and exit 2 indicates unavailable or malformed inputs. Append `--auto` to enable automatic selection with the recorded manual overrides. Use `--cold-auto` to clear calibration at each checkpoint, remove manual timing overrides and print learned transitions. This mode skips partial opening groups until slot zero. Both simulations report differences without treating them as failures. This recomputes timing decisions from observations, without rendering pictures, simulating game physics or replaying the GPU.

`sl_index` identifies the source token, `slot` is zero-based, and `mfg_group` is the first present number. `mfg_source` is 0 for unknown, 1 for an estimated group size and 2 for a reported size. Only interpret `mfg_original` for known groups. `delay_learned` and `delay_applied` use bits 1 for yaw and 2 for pitch. Applied means the reference selected before rendering. Inspect `fresh` for actual use. `p6_v1` stores scalar observations and an initial checkpoint for replay. Empty fields denote pictures outside the in-band decision path.

## Rotation renderer

**Direct rotation renderer (experimental)** is on by default below Subpixel rotation. The switch persists as FGDirectRotation. Disable it for an immediate NVIDIA Latewarp comparison. Keep the NVIDIA DLL installed. This path requires in-game FG, fresh mouse markers and subpixel rotation. When movement reprojection is available it requires mouse activity in the last 40 ms, leaving 20 ms before the idle handoff. A long stall after route selection can defer translation for one picture.

The direct blit uses the existing filtered scene and fixed overlays. Protected pixels and footprints crossing the weapon mask use the local scene. Exposed screen borders use reflected samples with Edge Blur or clamped samples when disabled. Check weapon silhouettes, ADS and the screen edges during rapid turns.

In the manual GPU recording, direct_rotation is 1 for direct fresh rotation, 0 for other paths and -1 for a direct blit without a valid fresh sample. Compare gpu_warp_blit_ms and total GPU time over similar active turns with the switch on and off.

## Streamline HUD compatibility

With HUD protection and Streamline capture enabled, the in-game FG path can preserve temporary UI color/alpha (tag 23) and alpha-only (tag 69) textures. It copies supported full-size textures on the supplied D3D12 direct command list while they are valid. The matching frame token selects the UI coverage for the group. Live tags valid through Present continue to use the original path. Unsupported or missing inputs leave the existing fallback logic in control.

The observer also accepts an all-zero nested resource ID on recognized version 0 or 1 texture descriptors after validation. It never rewrites the game's Streamline arguments. Both compatibility paths are automatic. The manual diagnostic log can report descriptor recovery and temporary UI snapshots.

## Frame pacing and input

The pacer rescales its history when the multiplier changes. Its final spin window starts at 625 µs and adapts between 125 and 1,000 µs based on timer wake errors. Slot 0 remains immediate. Compare fixed 4× and 6×, then dynamic transitions using the timing capture below. Check `pace_overrun_ms` and displayed frame intervals alongside CPU usage.

GameInput tracks movement independently. Live camera matrices are finalized before command submission in both presentation modes and stay unchanged until the slot fence completes. The legacy `late_latch` trace column stays zero. Fresh Mouse Sampling keeps its existing timing. Legacy live warps may use slightly older input if the GPU queue is deep.

STALKER 2 and Cyberpunk read their Draw Ahead mouse history and polling period under one lock. Streamline can pair legacy depth and HUDless tags with the next numbered camera on the same thread, viewport and present within 4 ms. This applies only to resources valid until present, outside the Cyberpunk HUD path. Explicit frame IDs take priority. A replacement viewport needs two observations after 500 ms of main-view inactivity.

F8 leaves MFG active and suspends extra mouse history writes unless calibration or tracing needs them. Check slow pans, stopping and restarting motion, F8 toggles, separate presentation and shutdown.

## MFG Unlock

Use the MFG Unlock tab in ReShade. Enable DLSS Frame Generation in the game and leave the multiplier under game control for the benchmark. For a game with only an on/off switch, choose a fixed multiplier from 2× through 6× in the tab. Dynamic MFG takes priority over fixed settings and needs a compatible Streamline runtime and driver. Turn Dynamic off before comparing fixed multipliers. Keep Frame Warp disabled for an MFG-only test. For a Frame Warp-only test leave game FG off.

The settings live in the RenoDX.MFGUnlock section of ReShade.ini. ForceMultiplier=0 follows the game. DynamicMFG=0 disables dynamic selection. DynamicTargetFPS sets the requested output rate in dynamic mode. Leave the external MFG/version.dll loader off and remove any duplicate MFG Unlock add-on before testing.

This build uses the public DLSS-G source. It excludes XeMFG and private kernel tables. The public fallback may differ in image quality from the upstream package. Check actual generated-frame counts and inspect fast motion for duplicates and artifacts.

## Frame Warp

Choose In the game's frames. Start with FG 2x, 100% and Auto. Try 70% if turns overshoot, then a 4 ms cap if needed. Repeat at 4x if supported. The displayed value is a target, never a measurement of latency saved. Check HUD, movement, bright edges and frame pacing with HDR on. Disable Frame Warp in the panel for comparison. Close the game and remove `reflex2warp.addon64` to uninstall.

## Fresh mouse sampling (FG)

In the Frame Warp panel, select **In the game's frames**, enable FG support and keep **Fresh mouse sampling (FG)** enabled (now on by default; persists as `FGFreshMouse` in `Reflex2Warp.ini` and stays on under **Reset FG timing**). Keep camera following and Reflex markers enabled. Turn the camera with the mouse for automatic sensitivity measurement or set sensitivity manually.

Mouse input is captured purely in-process at native 1000+ Hz via dynamically loaded Windows `GameInput` (`GameInput.dll` / `GameInputRedist.dll`, v0 ABI) without touching `RegisterRawInputDevices` and without any external helper `.exe`. Both the top-level **Status** section and **Advanced → Details** show the active input status and live measured polling rate (Hz).

The add-on matches the input marker to the rendered Streamline camera. For each picture it computes the remaining rotation to that camera and adds the new mouse counts since the marker. It replaces the predicted rotation and applies a smooth $C^1$ radial soft-knee rotation limit so fast flicks never hit a hard clipping wall. The FG lead controls continue to govern the ordinary prediction path. A missing camera match, stale timestamp, uncalibrated automatic yaw or inactive mouse leaves the standard path in place. Direct NGX games without a matching Streamline camera use the standard path too.

This experimental setting targets raw mouse look. Turn it off if smoothing, acceleration or variable sensitivity causes overshoot. Only use in offline single-player games.

Three independent switches live under Fresh mouse sampling (all default on):

* **Mouse smoothing** (`FGAimClock`) interpolates mouse history at a steady cadence and smooths small differences between mouse movement and camera updates. The existing on/off setting carries over. Disable for live mouse counts.
* **Max smoothing delay** (`FGMouseSmoothingMaxMs`, 1–40 ms, default 20 ms) limits the age of the requested mouse sample during startup, restarts and continuous motion. The clock can use less history. A smaller buffer can make bursts less smooth. This setting excludes rendering and display latency. Reset FG timing restores 20 ms. The Cyberpunk preset uses 5 ms.
* **Burst present pacing (FG)** (`FGBurstPace`): Submits slot `0` immediately (zero added latency) and paces burst-submitted slots `1..N-1` at 90% of the smoothed picture period right before final fresh mouse sampling and GPU submission. On GPUs without Hardware Flip Metering (such as unlocked RTX 40-series MFG), this prevents DXGI `FLIP_DISCARD` frame drops and burst-and-hold judder; on HFM systems where slots already arrive paced, it is a zero-wait no-op.
* **Subpixel rotation** (`FGSubpixel`): Uses the final submitted camera matrix to sample the scene (including HUD-separated `in.hudless` pictures with the HUD layer composited on top) via an anti-ringed 5-tap Catmull-Rom filter in the existing output pass, eliminating integer-pixel crawl and bilinear sharpness pulsing with zero added latency. With a matching first-person Fresh sample, translation is left to the game so camera bob does not disable filtering on generated pictures.

The in-game command-list ring is also expanded to 8 slots so 4×–6× MFG bursts do not stall on GPU fences.

## Design

* [JeanueOW](https://github.com/JeanueOW/reflex2warp/tree/0108301dee0c2bd22b558ed5398cdd1512f062fd) supplies camera matching, depth, HUD protection, presentation and FG cadence checks. New configurations default to in-game presentation.
* [chasmlol](https://github.com/chasmlol/reflex2-framewarp-reshade/tree/d102837cb6f0e0f68f7aacf0ce49b64b58a12385) varies prediction by camera profile in Cyberpunk. Here a universal percentage scales the validated picture interval without game offsets.
* [MFG Unlock](https://github.com/mavismmg/MFGAdaUnlock-RenoDx/tree/fd738a9c549d570783812e6842df7212c0a2185e/docs/framewarp.md) limits camera lead in milliseconds. This implementation caps the scaled interval for both real and generated pictures in an FG group. The public MFG Unlock source also supplies the multiplier controls, DLSS-G integration and Streamline interception. Its experimental warp path is disabled. Streamline observations are forwarded to Reflex2Warp before the original function runs.

## Build

Follow `.github/workflows/framewarp.yml` on Windows x64. It builds and tests the engine, generates the host and bridge compatibility files, then runs `apply.py`, `integrate_mfg.py` and `live/integrate.py` from the pinned Reflex2Warp checkout. It links the MFG object into the host and runs the timing, shader and composite checks. Production always builds the full package. The test branch also supports compatible DLL-only updates. See `LICENSE`, `LICENSE-MFG.txt`, `LICENSE-Detours.md` and `THIRD_PARTY_NOTICES.md` in the distribution.

## Present trace

In **In the game’s frames** mode, open **Advanced → Debug**, click **Record 60s diagnostic + GPU timings in 4s** and close the overlay. Use **Stop & save recording** to finish early. Recording ends after 60 seconds, 24,576 pictures, focus loss or a switch to Own presentation.

The add-on buffers diagnostic messages only during recording. It saves matching `FrameWarp-*.csv` and `FrameWarp-*.log` files beside the add-on after capture. The log uses milliseconds from the CSV origin and retains up to 512 messages of up to 1,023 bytes each. It reports messages dropped during contention or overflow. Startup messages are not retained. ReShade and other add-ons manage their own logs separately.

The `engine_commit` column identifies the active DLL for each in-band decision. A built-in engine reports `built-in`. Empty values mean no in-band observation. Record each build separately for exact replay.

The log reports Draw Ahead statistics for each game with sampled predictions. During capture only, a second prediction with braking disabled uses the same camera inputs and private state. It never writes to the game. `sampled` counts camera predictions with a mouse window, `enabled` counts those with braking enabled and `changed` counts changes above 0.0000001 radians. `shorter` counts reductions in angular lead magnitude. `mean_changed_deg` and `peak_deg` describe angular differences between predictions. These measurements cannot establish actual overshoot or latency. Counts cover the recording across reloads. Dropped samples are reported separately.

The timing CSV includes relative mouse motion, camera orientation and GPU timestamps. No pixel strips are recorded. Saving both files runs on the present thread after capture and can briefly interrupt the game.

- The GPU intervals cover common preparation, HUD composition including marker work, and remaining warp and blit commands. These intervals include any GPU bubbles or preemption. They exclude earlier native capture work and cannot isolate a single shader or measure input-to-display latency. Readback uses normal slot reuse with no extra fence wait. Missing GPU data, including the final in-flight slots, is −1.
- `slot_wait_ms` measures CPU wait for slot reuse (−1 on wait failure). `pace_wait_ms` covers the pacing loop including sleep and spin. `pace_overrun_ms` is the signed time from deadline to flush start. `flush_ms` times the ReShade flush (−1 if skipped).
- On fresh rows, `aim_source` distinguishes covered history, current input, missing-history fallback and rejected rotation. `aim_ms` is the requested history time. `packet_ms` is the latest packet timestamp in the final snapshot and can predate capture.
- `cp_menu_passthrough=1` marks a Cyberpunk menu frame left to the game. The add-on skips its command list, so submission and GPU timings are absent. Three consecutive advancing single-picture tokens with no new interpolation and an unchanged captured HUD allow early handover. This leaves the global FG inactivity timeout unchanged.
- `hud_serial` and `hud_previous` compare the candidate capture (zero if absent) with the previously committed HUD. Check readiness, epoch, exact match, hold and marker misses alongside composition. Holds are expected on generated pictures. `hud_fallback` means the fallback is available. These CPU decisions cannot confirm final pixel visibility.

Each row starts at ReShade present. Times use the same local QPC origin in milliseconds. `-99999` indicates missing time. The frame generation slot starts at zero. Generated is inferred from cadence, with `-1` for unknown. Reported distinguishes a reported group size from an estimate. DXGI `last_present_id` and `displayed_id` are separate observations at `finish_present`. Use only with successful `count_hr` and `stats_hr` respectively.

Angles are in radians. Mouse counts are relative to the start, sampled at the fresh read if available and otherwise at callback entry. For adjacent fresh rows with valid steps, estimated displayed yaw delta = `step_yaw + warp_yaw - previous warp_yaw`. Compare with the difference in `mouse_x` times `yaw_per_count`. Analogous for pitch.




## S.T.A.L.K.E.R. 2 enhancements

All three options default to on. Toggling **S.T.A.L.K.E.R. 2 enhancements** preserves individual preferences, including the saved Draw Ahead percentage. Applying the recommended settings restores all three, sets Draw Ahead to 100% and enables braking.

- **Compensate one-frame vertical camera delay** uses the previous real frame’s mouse Y position as the reference for live Fresh Mouse Sampling. It keeps horizontal input and sample timing unchanged. If the previous marker cannot be matched, it uses the standard reference. The manual trace records compensation as `pitch_delayed=1`.
- **Draw Ahead** predicts horizontal rotation before rendering. It requires Reflex markers and Follow game camera.
- **Protect ADS reticles & lasers** keeps those elements in a separate unwarped overlay.

Use **Apply recommended S.T.A.L.K.E.R. 2 settings** to configure in-game FG, Fresh Mouse Sampling and the other prerequisites and save the preset immediately.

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
* **Apply recommended Cyberpunk 2077 settings** button: One-click preset under **Game-specific → Cyberpunk 2077 enhancements** that sets every option to the recommended Cyberpunk 2077 HDR10 + MFG configuration (including Draw Ahead `100%`, Fresh mouse sampling on and Mouse smoothing on (5 ms maximum delay)), turns OFF generic HUD/weapon switches overridden by the Cyberpunk fixes (avoiding generic HUD scan overhead), and immediately saves `Reflex2Warp.ini`.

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
## FG rotation limit

In Advanced > Frame generation and artefacts, **FG rotation limit** controls first-person rotation-only corrections with Fresh Mouse Sampling and subpixel filtering. Standard uses a 2.5% edge budget on both axes. Wide horizontal raises only yaw to 4.5%. Wide both axes raises yaw and pitch to 4.5%. Largest correction still caps the angle. Edge blur only softens uncovered borders.

The setting is saved as FGRotationLimit (0, 1, 2 respectively). Profiles without this key default to Wide both axes. To match earlier blur-off behavior, use Standard or, if your side bars previously allowed wider turns, Wide horizontal.

## Black side bars

In Advanced > Frame generation and artefacts, choose Black side bars. Off is the default. Manual sets the same pixel width on both sides. Auto estimates the maximum horizontal exposure for FG rotation using the field of view, output aspect ratio and angle limits. It rounds up in eight-pixel steps and leaves two pixels for filtering. It does not follow individual mouse movements. Changes in FOV, resolution or warp settings may change Auto width. Manual stays fixed, subject to the 25% per-side safety cap. Bars do not change the rotation limit. Both wide modes use the same conservative automatic width.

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

Start with the camera status and any CP2077 entries in the manual diagnostic log. Check each candidate against the new executable, including function prototypes, object layouts, camera vtable targets and both ink tables. Add the verified fingerprint and addresses to `cp_profile.h` and register the profile in `lookup`. Reuse `abi251` only for compatible layouts. Verify reticle shader IDs separately if the game changes its shaders.

On a recognized build the addon checks the expected addresses first. Only the four long camera and look signatures can relocate automatically, and only on a unique match without a detected entry jump. Vehicle and marker hooks require exact addresses. Validate fast turns with markers entering view, static HUD overlap, ADS, vehicle entry and exit, and switching FrameWarp back on with MFG running.

## Draw Ahead

**Braking-aware prediction** defaults on under each game's Draw Ahead control. Switch it off for a live comparison. CyberpunkBraking and Stalker2Braking are saved independently. Each recommended preset restores braking for its game.

The limiter learns braking separately for each mouse axis from adjacent short windows. It shortens extrapolation while the mouse slows, drops it on clear reversals and limits predicted travel to estimated stopping distance plus what FrameWarp can correct. It leaves measured unread counts and controller rotation alone. STALKER 2 retains yaw-only ProcessViewRotation and separate vertical delay compensation. No changes to the smoothing clock, frame pacing or GPU passes.

Compare slow pans, fast turns with abrupt stops and left/right reversals, then repeat while aiming. Check for rebound and increased edge exposure. The optional 60-second trace remains manual.
