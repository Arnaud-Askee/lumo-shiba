@echo off
chcp 65001 >nul
title Installer Vulc
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0installer.ps1" %*
echo.
pause
