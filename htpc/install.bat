@echo off
setlocal

rem PressToRevive heartbeat installer for the HTPC (Windows 10).
rem
rem Copy this whole folder anywhere on the HTPC, then double click this file.
rem No administrator rights needed. Nothing is installed system wide.
rem
rem What it does, and nothing else:
rem   1. Copies ptr_heartbeat.ps1 into %LOCALAPPDATA%\PressToRevive
rem   2. Writes a launcher into the Startup folder so it runs at every log on
rem   3. Starts it now so you do not have to log out
rem
rem To undo all of it, double click uninstall.bat in this same folder.

set "DEST=%LOCALAPPDATA%\PressToRevive"
set "PS1=%DEST%\ptr_heartbeat.ps1"
set "STARTUP=%APPDATA%\Microsoft\Windows\Start Menu\Programs\Startup"
set "VBS=%STARTUP%\PressToRevive-Heartbeat.vbs"

echo.
echo  PressToRevive heartbeat installer
echo  ---------------------------------
echo    script   to  %PS1%
echo    launcher to  %VBS%
echo.

if not exist "%~dp0ptr_heartbeat.ps1" (
  echo  ERROR: ptr_heartbeat.ps1 is not in this folder.
  echo  Copy the whole htpc folder across, not just this one file.
  echo.
  pause
  exit /b 1
)

if not exist "%DEST%" mkdir "%DEST%"

copy /Y "%~dp0ptr_heartbeat.ps1" "%PS1%" >nul
if errorlevel 1 (
  echo  ERROR: could not copy the script to %DEST%
  echo.
  pause
  exit /b 1
)

rem The launcher is VBScript rather than a shortcut or a .bat because the 0
rem argument to Run starts PowerShell with no window at all. A .lnk or a .bat
rem flashes a black console window at every log on, which on a TV is obvious.
> "%VBS%" echo Set sh = CreateObject("WScript.Shell")
>>"%VBS%" echo sh.Run "powershell.exe -NoProfile -ExecutionPolicy Bypass -File ""%PS1%""", 0, False

if not exist "%VBS%" (
  echo  ERROR: could not write the launcher to the Startup folder.
  echo.
  pause
  exit /b 1
)

rem Stop any copy already running, so double clicking this twice does not
rem leave two beacons going.
powershell -NoProfile -ExecutionPolicy Bypass -Command "Get-WmiObject Win32_Process | Where-Object { $_.CommandLine -like '*ptr_heartbeat*' } | ForEach-Object { $_.Terminate() | Out-Null }" >nul 2>&1

start "" wscript.exe "%VBS%"

echo  Installed and running.
echo.
echo  It will start again automatically at every log on.
echo  The button's light should turn green within about 5 seconds.
echo.
pause
