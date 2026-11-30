@echo off
setlocal
title RDNA MLFG + Multi-Frame Generation - Local Shader Pack Setup
powershell -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0setup_shaders.ps1" %*
echo.
if %ERRORLEVEL% NEQ 0 (
    echo [ERROR] Setup failed with exit code %ERRORLEVEL%.
    pause
    exit /b %ERRORLEVEL%
)
echo [DONE] Global shader cache is ready! Now run install_game.bat to install into any game.
pause
