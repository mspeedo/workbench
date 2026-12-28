@echo off
setlocal
cd /d "%~dp0" || exit /b 1
python -m pip install --disable-pip-version-check pyinstaller || exit /b 1
python -m PyInstaller --clean --noconfirm --onefile --name FrameWarpBridge fw_bridge.py || exit /b 1
