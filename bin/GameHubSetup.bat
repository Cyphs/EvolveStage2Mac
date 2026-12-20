@echo off
rem GameHub: run this once with the game's Settings, Container, Install App.
rem Client updates need a working robocopy, and the client window stays blank without the settings below.
set "HERE=%~dp0"
set "SYS=%SystemRoot%\system32"
if exist "%SystemRoot%\sysnative\cmd.exe" set "SYS=%SystemRoot%\sysnative"
if exist "%SYS%\robocopy.exe" if not exist "%SYS%\robocopy.wine-stub.exe" copy /y "%SYS%\robocopy.exe" "%SYS%\robocopy.wine-stub.exe" >nul
copy /y "%HERE%robocopy.exe" "%SYS%\robocopy.exe" >nul
reg add "HKCU\Software\Wine\DllOverrides" /v robocopy.exe /t REG_SZ /d native,builtin /f >nul
set "L=HKCU\Software\Wine\AppDefaults\ModdedEvolveLauncher.exe"
reg add "%L%\Direct3D" /v renderer /t REG_SZ /d no3d /f >nul
reg add "%L%\DllOverrides" /v d3d11 /t REG_SZ /d builtin /f >nul
reg add "%L%\DllOverrides" /v d3d10core /t REG_SZ /d builtin /f >nul
reg add "%L%\DllOverrides" /v dcomp /t REG_SZ /d "" /f >nul
