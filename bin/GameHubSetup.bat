@echo off
rem GameHub: run this once with the game's Settings, Container, Install App.
rem Client updates need a working robocopy, and the client window stays blank without the settings below.
set "HERE=%~dp0"
set "SYS=%SystemRoot%\system32"
if exist "%SystemRoot%\sysnative\cmd.exe" set "SYS=%SystemRoot%\sysnative"
if exist "%SYS%\robocopy.exe" if not exist "%SYS%\robocopy.wine-stub.exe" copy /y "%SYS%\robocopy.exe" "%SYS%\robocopy.wine-stub.exe" >nul
copy /y "%HERE%robocopy.exe" "%SYS%\robocopy.exe" >nul || goto failed
reg add "HKCU\Software\Wine\DllOverrides" /v robocopy.exe /t REG_SZ /d native,builtin /f >nul || goto failed
set "L=HKCU\Software\Wine\AppDefaults\ModdedEvolveLauncher.exe"
reg add "%L%\Direct3D" /v renderer /t REG_SZ /d no3d /f >nul || goto failed
reg add "%L%\DllOverrides" /v d3d11 /t REG_SZ /d builtin /f >nul || goto failed
reg add "%L%\DllOverrides" /v d3d10core /t REG_SZ /d builtin /f >nul || goto failed
reg add "%L%\DllOverrides" /v dcomp /t REG_SZ /d "" /f >nul || goto failed
exit /b 0

:failed
rem Shown in Notepad, because GameHub may not show this window.
(
echo GameHubSetup did not finish, so client updates or the client window may not work.
echo Run it from the unzipped folder, with the other files from bin next to it, then try again.
) > "%TEMP%\GameHubSetup.txt"
start "" notepad.exe "%TEMP%\GameHubSetup.txt"
exit /b 1
