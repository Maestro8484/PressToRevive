# PressToRevive heartbeat beacon
#
# Runs on the HTPC. Broadcasts a small UDP packet every few seconds while
# this machine is awake and someone is logged in. The PressToRevive button
# listens for it: heard recently means the green light, silence means the red
# one.
#
# Why a beacon rather than the button pinging this machine: this box only has
# Modern Standby, which Windows itself labels "Network Connected". A sleeping
# machine can still answer pings and still accept TCP connections, so neither
# of those tells an awake machine apart from a sleeping one. A process that
# has been suspended cannot send anything, so silence is a real answer.
#
# This must run as the logged-in user, not as SYSTEM or as a service.
# Modern Standby's Desktop Activity Moderator suspends user processes but
# leaves services running, so a service would keep beating while the machine
# was asleep and the light would lie.
#
# Install with install.ps1 in this same folder. Remove with uninstall.ps1.

$ErrorActionPreference = 'Continue'

# Must match HEARTBEAT_PORT and HEARTBEAT_MAGIC in include/config.h
$port  = 40404
$magic = 'PTR-ALIVE'

# Seconds between beats. This is what sets how quickly the button's light
# turns green once this machine is awake, so it is the number to shorten if
# that ever feels sluggish. Must stay comfortably under a quarter of
# HEARTBEAT_TIMEOUT_MS in include/config.h, so that a few lost broadcasts do
# not make the light flicker to red.
$interval = 2

# Sent to both the directed subnet broadcast and the limited broadcast.
# Some access points forward one and drop the other, and two small packets
# every two seconds costs nothing, so we do not gamble on which.
$targets = @('192.168.1.255', '255.255.255.255')

$payload = [System.Text.Encoding]::ASCII.GetBytes("$magic`:$env:COMPUTERNAME")

$udp = New-Object System.Net.Sockets.UdpClient
$udp.EnableBroadcast = $true

$endpoints = foreach ($t in $targets) {
    New-Object System.Net.IPEndPoint([System.Net.IPAddress]::Parse($t), $port)
}

while ($true) {
    foreach ($ep in $endpoints) {
        try { [void]$udp.Send($payload, $payload.Length, $ep) } catch { }
    }
    Start-Sleep -Seconds $interval
}
