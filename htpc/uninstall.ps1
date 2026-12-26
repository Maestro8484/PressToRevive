# Removes the PressToRevive heartbeat from this machine, completely.
#
# Run this ON THE HTPC, as the normal user. No administrator rights needed.
#
# After this runs, nothing of PressToRevive remains on the HTPC. The button
# itself carries on working, it just stops knowing whether this machine is
# awake, so its light sits on the red pulse.

$ErrorActionPreference = 'Continue'

$installDir = Join-Path $env:LOCALAPPDATA 'PressToRevive'
$startupDir = [Environment]::GetFolderPath('Startup')
$launcher   = Join-Path $startupDir 'PressToRevive-Heartbeat.vbs'

Write-Host "Removing PressToRevive heartbeat"

# 1. Stop it running now.
$procs = Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" |
    Where-Object { $_.CommandLine -and $_.CommandLine -like '*ptr_heartbeat.ps1*' }

if ($procs) {
    foreach ($p in $procs) {
        Write-Host "  stopping PID $($p.ProcessId)"
        try { Stop-Process -Id $p.ProcessId -Force } catch { Write-Warning "  could not stop PID $($p.ProcessId)" }
    }
} else {
    Write-Host "  not currently running"
}

# 2. Stop it starting at log on.
if (Test-Path $launcher) {
    Remove-Item $launcher -Force
    Write-Host "  removed launcher from Startup"
} else {
    Write-Host "  no launcher in Startup"
}

# 3. Remove the script and its folder.
if (Test-Path $installDir) {
    Remove-Item $installDir -Recurse -Force
    Write-Host "  removed $installDir"
} else {
    Write-Host "  no install folder"
}

Write-Host ""
Write-Host "Done. Nothing of PressToRevive is left on this machine."
