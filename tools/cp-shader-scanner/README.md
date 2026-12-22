# Cyberpunk Shader Scanner

Extract the ZIP. Put CyberpunkShaderScanner.exe next to the game's engine folder and double-click it, or drag engine/shader_final.cache onto the extracted EXE. The game can stay closed. No installation, admin privileges, Python or network connection required.

Share only Cyberpunk-Shader-Report.txt. It is written beside the scanner, falling back to the Windows temporary directory. Each scan replaces the previous report. The console prints the destination. The cache is mapped read-only. The report contains shader IDs, digest, byte counts and selected technique names. No bytecode or local paths are included.

Each pair of IDs lists FrameWarp first and the VR port second. The same row means both hashes were calculated on identical bytes. A match in the cache does not establish that a specific draw uses that shader. Same-material, trace, keyword and shared-vertex matches are leads only. Some scope glass may carry scenery. Confirm by selectively hiding draws before changing the addon. A missing ID can also mean a recompile, runtime modification or a different cache. This scanner only reads shader_final.cache.

## Development

Build with MSVC x64 using the command in the workflow, or g++ -std=c++17 -O2 scanner.cpp -o scanner on Linux. Run python test.py followed by the executable path to exercise synthetic fixtures. For unattended Windows runs pass the cache path followed by --no-pause. Exit codes are 0 for a parsed cache, 2 for a partial report with unrecognized metadata, 1 for failure.

Layout reference and VR IDs from [cyberpunk-vr-port at 6f55ff2](https://github.com/dariulone/cyberpunk-vr-port/tree/6f55ff22e11f22ce450e43591b39360f1de39443), specifically tools/patchday/shader_pairs.py, cvr-render/src/used_moved_exports.rs and cvr-gpu/src/optics.rs. FrameWarp IDs from framewarp/cp_profile.h. The scanner interprets the first two technique slots as VS and PS, and rejects ambiguous eight-byte key prefixes.
