@echo off
setlocal

rem Removes the PressToRevive heartbeat from this machine, completely.
rem Double click it. No administrator rights needed.
rem
rem Afterwards nothing of PressToRevive remains here. The button carries on
rem working, it just stops knowing whether this machine is awake, so its
rem light sits on the slow red pulse.

set "DEST=%LOCALAPPDATA%\PressToRevive"
set "STARTUP=%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup"
set "VBS=%STARTUP%\PressToRevive-Heartbeat.vbs"

echo.
echo  PressToRevive heartbeat remover
echo  -------------------------------
echo.

echo  Stopping it...
powershell -NoProfile -ExecutionPolicy Bypass -Command "Get-WmiObject Win32_Process | Where-Object { $_.CommandLine -like '*ptr_heartbeat*' } | ForEach-Object { $_.Terminate() | Out-Null }" >nul 2>&1

if exist "%VBS%" (
  del /F /Q "%VBS%"
  echo  Removed the Startup launcher.
) else (
  echo  No Startup launcher found.
)

if exist "%DEST%" (
  rd /S /Q "%DEST%"
  echo  Removed %DEST%
) else (
  echo  No install folder found.
)

echo.
echo  Done. Nothing of PressToRevive is left on this machine.
echo.
pause
