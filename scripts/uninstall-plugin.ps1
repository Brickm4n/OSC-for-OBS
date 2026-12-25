# uninstall-plugin.ps1 - remove the OSC-for-OBS plugin from OBS
# Self-elevates: a UAC prompt will appear.

$ErrorActionPreference = "Stop"
$Dest = "C:\ProgramData\obs-studio\plugins\osc-for-obs"

$isAdmin = ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()
           ).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host "Requesting administrator rights..."
    Start-Process powershell -Verb RunAs -ArgumentList @(
        "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", '`"' + $PSCommandPath + '`"'
    )
    exit
}

if (Test-Path $Dest) {
    Remove-Item $Dest -Recurse -Force
    Write-Host "Removed: $Dest" -ForegroundColor Green
} else {
    Write-Host "Plugin not installed at $Dest" -ForegroundColor Yellow
}

Write-Host ""
Write-Host "Config (if any) remains at: %APPDATA%\obs-studio\plugin_config\osc-for-obs"
Write-Host "Restart OBS Studio for the removal to take effect."