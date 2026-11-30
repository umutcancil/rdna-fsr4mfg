@echo off
setlocal
title RDNA MLFG + Multi-Frame Generation - Universal Game Installer
powershell -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0install_game.ps1" %*
echo.
pause
