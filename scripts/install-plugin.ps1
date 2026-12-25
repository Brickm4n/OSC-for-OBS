# install-plugin.ps1 - install the OSC-for-OBS plugin into OBS
#
# OBS 30+ scans C:\ProgramData\obs-studio\plugins\<name>\<name>.dll for
# third-party plugins (same location obs-websocket/DistroAV use).
# Self-elevates: a UAC prompt will appear.
#
# Usage:  .\install-plugin.ps1 [-DllPath <path-to-osc-for-obs.dll>]

param(
    [string]$DllPath = (Join-Path $PSScriptRoot "osc-for-obs.dll")
)

$ErrorActionPreference = "Stop"
$Dest = "C:\ProgramData\obs-studio\plugins\osc-for-obs"

# --- self-elevate -------------------------------------------------------------
$isAdmin = ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()
           ).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host "Requesting administrator rights..."
    Start-Process powershell -Verb RunAs -ArgumentList @(
        "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", '`"' + $PSCommandPath + '`"',
        "-DllPath", '`"' + $DllPath + '`"'
    )
    exit
}

# --- install -------------------------------------------------------------------
if (-not (Test-Path $DllPath)) {
    Write-Host "ERROR: plugin DLL not found: $DllPath" -ForegroundColor Red
    exit 1
}

New-Item -ItemType Directory -Force -Path $Dest | Out-Null
Copy-Item $DllPath (Join-Path $Dest "osc-for-obs.dll") -Force

$installed = Get-Item (Join-Path $Dest "osc-for-obs.dll")
Write-Host ""
Write-Host "Installed: $($installed.FullName)" -ForegroundColor Green
Write-Host "Size:      $([math]::Round($installed.Length / 1KB)) KB"
Write-Host "Built:     $($installed.LastWriteTime)"
Write-Host ""
Write-Host "Restart OBS Studio to load the plugin."
Write-Host "After restart: Docks -> OSC for OBS (right-click the menu bar if hidden)."