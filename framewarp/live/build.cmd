@echo off
setlocal
set "flags=/nologo /std:c++17 /EHsc /O2 /MT /DNOMINMAX /W3 /permissive-"
if not defined GITHUB_SHA set "GITHUB_SHA=local"
python framewarp/live/embed.py || exit /b 1
mkdir live-tests || exit /b 1
pushd live-tests
set "src=..\framewarp\live"
cl %flags% /LD /DFW_COMMIT=\"%GITHUB_SHA%\" %src%\engine.cpp /Fe:a.dll || exit /b 1
cl /nologo /std:c11 /O2 /MT %src%\contract.c a.lib /Fe:contract.exe || exit /b 1
contract.exe || exit /b 1
cl %flags% /LD /DFW_TEST_FAILED_PROBE %src%\engine.cpp /Fe:probe.dll || exit /b 1
cl %flags% /LD /DFW_TEST_B %src%\engine.cpp /Fe:b.dll || exit /b 1
cl %flags% /LD /DFW_TEST_BAD_ABI %src%\engine.cpp /Fe:bad.dll || exit /b 1
cl %flags% /LD /DFW_TEST_BAD_INIT %src%\engine.cpp /Fe:missing.dll || exit /b 1
cl %flags% %src%\test.cpp /Fe:reload.exe || exit /b 1
reload.exe || exit /b 1
cl %flags% %src%\test_adapters.cpp /Fe:adapters.exe || exit /b 1
adapters.exe || exit /b 1
cl %flags% %src%\test_phase6.cpp /Fe:phase6.exe || exit /b 1
phase6.exe || exit /b 1
cl %flags% %src%\test_phase8.cpp /Fe:phase8.exe || exit /b 1
phase8.exe || exit /b 1
cl %flags% %src%\test_availability.cpp /Fe:availability.exe || exit /b 1
availability.exe || exit /b 1
cl %flags% %src%\replay.cpp /Fe:FrameWarpReplay.exe || exit /b 1
FrameWarpReplay.exe phase6.csv || exit /b 1
FrameWarpReplay.exe phase6.csv --cold-auto || exit /b 1
copy a.dll ..\FrameWarpEngine.dll || exit /b 1
popd
