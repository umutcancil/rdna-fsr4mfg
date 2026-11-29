@echo off
setlocal
title RDNA MLFG + Multi-Frame Generation - Local Shader Pack Setup
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup_shaders.ps1" %*
echo.
if %ERRORLEVEL% NEQ 0 (
    echo [ERROR] Setup failed with exit code %ERRORLEVEL%.
    pause
    exit /b %ERRORLEVEL%
)
echo [DONE] You can now launch your game! Press [Home] in-game for 2x/3x/4x menu.
pause
