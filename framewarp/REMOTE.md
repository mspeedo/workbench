# FrameWarp remote diagnostics v1

This opt-in companion works with the integrated D3D12 FrameWarp add-on and stock ReShade with full add-on support. The X36 profiler and benchmark are not required. Use only in offline single-player games where add-ons are allowed.

## Setup

1. Install reflex2warp.addon64 and FrameWarpBridge.exe together in the game folder. Keep your existing FrameWarp INI. Use the build's matching pair. No helper is needed if you leave remote diagnostics off.
2. The helper uses the same private mspeedo/x36-bridge-mailbox repository as X36, under a separate framewarp/ prefix. Use a fine-grained GitHub token restricted to that repository with Contents read/write. Never share it in chat or commit it. Place the token alone in a UTF-8 token.txt beside FrameWarpBridge.exe. Double-clicking the helper verifies this file without saving a second copy. At session start the helper checks X36_BRIDGE_TOKEN, then the adjacent token.txt, then the Windows user-encrypted credential, then %LOCALAPPDATA%\X36Bridge\token.txt. A missing or blank adjacent file is skipped. Keep plaintext credentials private and out of shared game folders. For encrypted storage instead, remove the adjacent file and double-click FrameWarpBridge.exe to enter the token locally. Delete %LOCALAPPDATA%\X36Bridge\framewarp.dpapi to remove that saved copy.
3. In the overlay choose Start remote diagnostics. Wait for Online. Tell the operator the game and the eight-character identifier. Leave the game running in the foreground for captures. Use In the game's frames for timing. No overlay interaction is needed between requests. A capture may need you to turn, aim or reproduce an issue.
4. Stop remote diagnostics ends local participation. Exiting the game also ends the session. No automatic restart or session expiry. A request already in transit can finish. Existing private GitHub commits remain in history. Revoking the token stops future access.

## What is shared

The helper polls GitHub from a separate local process. No network I/O occurs on the rendering thread. A local mapping carries typed requests, session state and the last 4096 FrameWarp diagnostic lines. Status includes the game executable name, frame count, resolution and add-on flags. Results may include camera pose, relative mouse motion, timing, shader container identifiers, resource identifiers and formats. Only diagnostic CSV files produced by the requested capture are eligible. No pixel strips, desktop images, full game logs, arbitrary file reads, executable commands, game input automation or game memory access through the mailbox. Raw results persist in the private repository. Use raw=false for timing summaries only. Keep the mailbox private and restrict writers. Only one active game should use the discovery pointer at a time.

## Operator protocol

Read framewarp/status.json and verify the session with the user. The helper refreshes this pointer about every three minutes, plus after jobs. Check sessions/<session>/closed.json if a game exited. An old pointer alone does not prove a running connection. The request path in status is relative to the repository root. Write one JSON request to that path using the file's current blob SHA when replacing. Use the active full session ID and an increasing positive integer seq. Wait for completion before replacing it. The helper polls about every five seconds. Delays and capture lengths apply only to a job.

```json
{"session":"<full session from status>","seq":1,"jobs":[{"op":"status"},{"op":"survey","seconds":15,"frames":8},{"op":"render","scope":"all","format":90,"frames":12}]}
```

| Operation | Data |
|---|---|
| status | Current resolution, add-on flags, presentation count and capture state |
| logs | Recent add-on diagnostic lines, optional contains substring |
| render | Screen-sized draws, clear operations, barriers, dispatches and copies. scope=all expands draw discovery to other 2D sizes. format selects a numeric render target format, zero means any. |
| timing | Per-present CSV with CPU pacing, mouse, camera, FG and HUD decisions |
| gpu | Timing plus GPU timestamp queries |
| survey | Render trace followed by GPU timing in the same request |

Up to 8 ordered jobs, 8192 request bytes. Per job delay 0–120 seconds, frames 1–32 (default 8), seconds 1–60 (default 12, plus four-second warmup, 24576-row limit), raw true/false, contains up to 96 characters. Rendering trace budget is 3000 lines. Status flag bits from low to high are enabled, FG, warping, depth, HUD, Streamline HUD, STALKER 2 enhancements, own presentation. A requested trace can alter timing. For steady-state performance use a separate gpu job.

Results go to framewarp/sessions/<session>/<seq>/result.json. Each result includes a summary or error. Individual results are also published for multi-job requests. Concatenate the base64-decoded gzip_part values from the listed parts in order, decompress once and verify the SHA-256 digest of the original bytes. Open the CSV with a standard CSV reader. A short log appears inline. Unknown operations, paths and stale sequence numbers cannot start a capture. Check rejected.json for invalid envelopes. The helper has no autonomous AI worker. An operator must submit and interpret jobs while the session is active.

The probes work at the ReShade/D3D12 and FrameWarp boundaries. The ps value is a prefix of the existing DXBC/DXIL container digest in little-endian order, not a bytecode dump. Zero indicates unavailable metadata. New engine-specific data sources, unobserved shader inputs or additional instrumentation need a new build.

## STALKER 2 view discovery (Phase 1)

Use the matching bridge and add-on, the STALKER 2 enhancements checkbox and in-game presentation. The game must stay in the foreground. The operator can send the following jobs separately, using the existing request protocol. Hold each pose until its capture completes. Use the same spot and direction with the same graphics settings for all comparisons.

```json
{"op":"s2view","scene":"holstered","frames":24}
{"op":"s2view","scene":"equipped","frames":24}
{"op":"s2view","scene":"ads","frames":24}
{"op":"s2view","scene":"alternate","frames":24}
{"op":"s2view","scene":"turn","frames":24}
```

The operator supplies the scene label. It does not control the game or detect a weapon. The last usable holstered baseline stays in the helper until a replacement baseline or session end. A failed baseline clears it. Results include up to 40 recurring single-instance indexed draw candidates absent from that baseline. Compare across weapons and repeat with the same background to exclude incidental scene changes. The signature is a hypothesis, never an object ID. Zero shader IDs mean unavailable. Draws with six or fewer indices, indirect draws, and command lists without observed bindings can be missed. Recording covers the add-on's present counter, not GPU execution order. Diagnostic captures may perturb timing.

Camera rows report the main viewport Streamline constants including its 16 projection coefficients, vertical FOV in radians, position, forward direction, frame token, present number, CPU milliseconds since the start and elapsed time from a matched Reflex marker (null if unavailable). Camera flags from bit 0 indicate token, orientation, position, depth and clip-to-previous validity. This does not read UE camera manager objects or weapon-specific matrices.

Raw S2V draw records contain VS and PS digest prefixes, index count, instances, first index, flags (DSV, depth test, known pipeline, then blend bits), width, height, format, color count, call count, hexadecimal present mask, first and last CPU times in milliseconds. Target dimensions use the first color target, or depth if no color is bound. Up to 3072 unique signatures and 128 camera samples are collected per job. Overflow is reported and suppresses automatic comparison. Set raw=false to skip the packed log. Camera summaries and comparison results remain included. Use 1–32 presents, default 8, and allow several real frames at the current FG multiplier.

### STALKER 2 camera discovery

In the STALKER 2 panel enable **Camera discovery** and wait for "ready for s2view" and increasing Calls. This local setting persists. Disabling it stops observation, and restarting with it disabled removes the hook. The checkbox is off by default. With **Camera yaw test** off (default), observation never changes the game view. The optional observer checks a UE5.5 camera component writer based on [Camera Tweaks](https://github.com/Elhait/STALKER-2-Camera-Tweaks-and-Ultrawide-for-UE-5.5.4) and requires a unique match, function boundary and compatible argument moves. Other builds can report unavailable.

Use the matching companion and send `{"op":"s2view","scene":"turn","frames":32}` during a steady horizontal turn, then repeat with vertical motion and ADS. The normal capture also records time, position, pitch, yaw, roll and horizontal FOV from the UE candidate. Compare summary.camera_probe, independently of the geometry usable flag. State 0–5 means waiting, absent, ambiguous, unsupported, hook failure or listening respectively. Calls are cumulative, sample counts are per capture. Raw UE rows use milliseconds relative to capture start, centimeters and degrees.

The companion ranks fixed offsets between time-ordered UE samples and unique Streamline tokens. It compares direction and position, allowing up to 150 ms between samples. A candidate needs at least four pairs, at least 1 degree of motion, median angular error at most 0.15 degrees, peak error at most 0.5 degrees and median position error at most 5 cm. These are exploratory thresholds. Static or ambiguous captures cannot establish timing. Matching is evidence of a shared pose, not proof of final render ownership. No prediction is enabled.

### Stationary yaw test

For offline gameplay, stand still with a weapon visible. Use in-game presentation, FrameWarp and STALKER 2 enhancements. Enable Camera discovery. Switch Camera yaw test from Off to Right (+1 degree), then Left (-1 degree), then Off. Both selectors persist. Do not fire during this experiment. For a clean visual test disable fresh mouse sampling and weapon protection. F8 suspends FrameWarp and the test together.

Three distinct matching Streamline tokens are required before the observer can adjust the returned yaw. Moving beyond the stationary tolerance suspends offsets until a stable view is acquired again. UE writes counts adjusted function returns, including repeats. Streamline matches counts distinct tokens showing the selected offset. This only tests propagation. UE may also use this view for aiming or other gameplay. There is no prediction or compensation.

During this test s2view reports original UE poses. Use the raw rows for analysis. On the observed build the same view repeats seven times and UE positions are world coordinates while Streamline positions are near zero. The bridge's generic pose comparison may report a mismatch. Compare rotation and projection after grouping repeated calls, and check the in-game match counter.

## Bridge builds

The STALKER 2 workflow includes FrameWarpBridge.exe in every package. For add-on-only updates with unchanged bridge source and packaging script, keep the installed bridge and replace reflex2warp.addon64. Install both files when the bridge changes.

Windows builds reuse a verified executable keyed by fw_bridge.py and build_bridge.cmd. A change to either file or an empty cache triggers a fresh build. The Python tests and executable startup check run every time. For a one-off rebuild, set the workflow_dispatch input rebuild_bridge to true. This bypasses the cache for that package. To refresh the shared build after changing dependencies, update build_bridge.cmd.

### STALKER 2 camera Draw Ahead

Under STALKER 2 enhancements, enable Draw Ahead locally. This persistent experimental option arms the camera hook independently of Camera discovery and clears the stationary yaw test. Start at 100% with Frame Warp, Reflex markers, Follow game camera and fresh mouse sampling enabled. The percentage scales the measured camera-to-warp prediction horizon. The first test limits total rotation to 5 degrees. Look for increasing predicted matches while turning. A mismatch suspends prediction until the view is confirmed again. No bridge or capture is required.

The weapon and sights move with the UE view. Check ADS alignment before firing. Weapon protection only affects the remaining warp. Disable Draw Ahead to stop new predictions. With discovery also disabled, restarting unloads the hook.
