@echo off
rem Same as PlayEvolve.bat, but starts the Evolve Client Test Environment.
set "HERE=%~dp0"
start "" "%HERE%drwatch.exe" Evolve.exe "%HERE%drshim.dll" 3000 ModdedEvolveLauncher.exe
start "" "%HERE%drwatch.exe" ModdedEvolveLauncher.exe "%HERE%drgate.dll" 1500 ModdedEvolveLauncher.exe
start "" "%LOCALAPPDATA%\Programs\EvolveClientTestEnvironment\ModdedEvolveLauncher.exe"
