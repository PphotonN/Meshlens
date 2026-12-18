@echo off
rem Builds Meshlens (needs Visual Studio 2022 with C++).
rem   Build.cmd            the program into build\Release
rem   Build.cmd installer  one Setup.exe into dist\installer
setlocal
cd /d "%~dp0"
if /i "%~1"=="installer" (
  powershell -NoProfile -ExecutionPolicy Bypass -File installer\build-installer.ps1 || exit /b 1
  exit /b 0
)
powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1 || exit /b 1
