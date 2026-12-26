# Installs the PressToRevive heartbeat on this machine.
#
# Run this ON THE HTPC, as the normal user. No administrator rights needed
# and nothing is installed system-wide.
#
# What it does, and nothing else:
#   1. Copies ptr_heartbeat.ps1 to %LOCALAPPDATA%\PressToRevive\
#   2. Writes a tiny launcher into your Startup folder so it runs at log on
#   3. Starts it now so you do not have to log out
#
# To undo all of it: run uninstall.ps1 in this same folder.

$ErrorActionPreference = 'Stop'

$srcScript = Join-Path $PSScriptRoot 'ptr_heartbeat.ps1'
if (-not (Test-Path $srcScript)) {
    throw "Cannot find ptr_heartbeat.ps1 next to this script. Copy the whole htpc folder across, not just install.ps1."
}

$installDir  = Join-Path $env:LOCALAPPDATA 'PressToRevive'
$dstScript   = Join-Path $installDir 'ptr_heartbeat.ps1'
$startupDir  = [Environment]::GetFolderPath('Startup')
$launcher    = Join-Path $startupDir 'PressToRevive-Heartbeat.vbs'

Write-Host "Installing PressToRevive heartbeat"
Write-Host "  script   -> $dstScript"
Write-Host "  launcher -> $launcher"
Write-Host ""

if (-not (Test-Path $installDir)) {
    New-Item -ItemType Directory -Path $installDir | Out-Null
}
Copy-Item $srcScript $dstScript -Force

# The launcher is a two line VBScript rather than a shortcut because the 0
# argument to Run starts PowerShell with no window at all. A .lnk or a .bat
# flashes a console window at every log on, which on a TV is very visible.
$vbs = @"
' PressToRevive heartbeat launcher. Starts the beacon with no visible window.
' Delete this file to stop the heartbeat running at log on.
Set sh = CreateObject("WScript.Shell")
sh.Run "powershell.exe -NoProfile -ExecutionPolicy Bypass -File ""$dstScript""", 0, False
"@
Set-Content -Path $launcher -Value $vbs -Encoding ASCII

# Start it now rather than making you log out and back in.
$already = Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" |
    Where-Object { $_.CommandLine -and $_.CommandLine -like '*ptr_heartbeat.ps1*' }

if ($already) {
    Write-Host "Already running, PID $($already.ProcessId). Leaving it alone."
} else {
    Start-Process wscript.exe -ArgumentList "`"$launcher`"" -WindowStyle Hidden
    Start-Sleep -Seconds 2
    $now = Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" |
        Where-Object { $_.CommandLine -and $_.CommandLine -like '*ptr_heartbeat.ps1*' }
    if ($now) {
        Write-Host "Started, PID $($now.ProcessId)."
    } else {
        Write-Warning "Launcher ran but no heartbeat process found. Check Windows Defender or your execution policy."
    }
}

Write-Host ""
Write-Host "Done. The button's light should turn green within about 5 seconds."
Write-Host "To remove it later, run uninstall.ps1 from this same folder."
