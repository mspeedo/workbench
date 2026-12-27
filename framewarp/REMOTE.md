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
