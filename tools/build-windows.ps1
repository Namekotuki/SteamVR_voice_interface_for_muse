# Build SteamVR Voice Interface for Muse on Windows (Visual Studio 2022 + CMake required).
$ErrorActionPreference = "Stop"
Set-Location (Join-Path $PSScriptRoot "..")
cmake -S . -B build -A x64
cmake --build build --config Release
Write-Host ""
Write-Host "Built: build\Release\steamvr-voice-interface-for-muse.exe"
Write-Host "Start SteamVR, connect Steam Frame, then run the exe."
Write-Host "Headless check: build\Release\steamvr-voice-interface-for-muse.exe --demo"
