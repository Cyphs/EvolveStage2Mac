@echo off
rem Modded Evolve on CrossOver (Apple Silicon). Keep this file in the same folder as the other files from bin.
rem drshim.dll emulates hardware breakpoints inside the game; drgate.dll makes the client's stall recorder safe with it.
rem drwatch loads each DLL into its program when that program starts (one watcher per program; a second copy exits at once).
set "HERE=%~dp0"
start "" "%HERE%drwatch.exe" Evolve.exe "%HERE%drshim.dll"
start "" "%HERE%drwatch.exe" ModdedEvolveLauncher.exe "%HERE%drgate.dll" 1500
start "" "%LOCALAPPDATA%\Programs\Modded Evolve\ModdedEvolveLauncher.exe"
