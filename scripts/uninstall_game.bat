@echo off
setlocal
title NoExcuse (noexcuse-fg) - Uninstall from Game
powershell -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0install_game.ps1" -Uninstall %*
echo.
pause
