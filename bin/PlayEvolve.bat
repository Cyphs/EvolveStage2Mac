@echo off
rem Modded Evolve on CrossOver (Apple Silicon): start the breakpoint shim watcher, then the Modded Evolve client.
rem Keep this file in the same folder as drwatch.exe and drshim.dll.
set "HERE=%~dp0"
tasklist | find /i "drwatch.exe" >nul || start "" "%HERE%drwatch.exe" Evolve.exe "%HERE%drshim.dll"
start "" "%LOCALAPPDATA%\Programs\Modded Evolve\ModdedEvolveLauncher.exe"
