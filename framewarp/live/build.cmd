@echo off
setlocal
set "flags=/nologo /std:c++17 /EHsc /O2 /MT /DNOMINMAX /W3 /permissive-"
if not defined GITHUB_SHA set "GITHUB_SHA=local"
mkdir live-tests || exit /b 1
pushd live-tests
set "src=..\framewarp\live"
cl %flags% /LD /DFW_COMMIT=\"%GITHUB_SHA%\" %src%\engine.cpp /Fe:a.dll || exit /b 1
cl %flags% /LD /DFW_TEST_B %src%\engine.cpp /Fe:b.dll || exit /b 1
cl %flags% /LD /DFW_TEST_BAD_ABI %src%\engine.cpp /Fe:bad.dll || exit /b 1
cl %flags% /LD /DFW_TEST_BAD_INIT %src%\engine.cpp /Fe:missing.dll || exit /b 1
cl %flags% %src%\test.cpp /Fe:reload.exe || exit /b 1
reload.exe || exit /b 1
copy a.dll ..\FrameWarpEngine.dll || exit /b 1
popd
