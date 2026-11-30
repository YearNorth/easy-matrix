# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
# Load-only frontend smoke test in a disposable portable copy. No UI automation.
# This deliberately does not claim a normal frontend shutdown or save-roundtrip test.
param([string]$OBSRoot = "$env:ProgramFiles\obs-studio", [string]$Build = 'build-release-win')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$temporary = Join-Path $env:TEMP ('EasyMatrix-OBS-smoke-' + [guid]::NewGuid())
New-Item -ItemType Directory $temporary | Out-Null
& robocopy.exe $OBSRoot $temporary /E /R:0 /W:0 /NFL /NDL /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { throw 'Could not create portable OBS test copy' }
Get-ChildItem $temporary -Filter easy-matrix.dll -Recurse | Remove-Item -Force
$plugin = Join-Path $temporary 'plugins\easy-matrix'
New-Item -ItemType Directory -Force "$plugin\data" | Out-Null
Copy-Item (Join-Path $root "$Build\easy-matrix.dll") $plugin
New-Item -ItemType File (Join-Path $temporary 'portable_mode.txt') | Out-Null
$config = Join-Path $temporary 'config\obs-studio'
New-Item -ItemType Directory -Force $config | Out-Null
"[General]`r`nFirstRun=true`r`nEnableAutoUpdates=false`r`n" | Set-Content -Encoding ASCII "$config\global.ini"
$process = Start-Process "$temporary\bin\64bit\obs64.exe" -WorkingDirectory "$temporary\bin\64bit" `
    -ArgumentList @('--portable', '--multi', '--disable-updater', '--disable-missing-files-check') -PassThru
$null = $process.Handle
"Portable OBS test directory: $temporary" | Set-Content (Join-Path $root "$Build\windows-frontend-location.txt")
try {
    $deadline = (Get-Date).AddSeconds(60)
    $text = ''
    do {
        Start-Sleep -Seconds 2
        $process.Refresh()
        $log = Get-ChildItem "$config\logs\*.txt" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($log) { $text = Get-Content $log.FullName -Raw }
    } while ($text -notmatch 'Startup complete' -and -not $process.HasExited -and (Get-Date) -lt $deadline)
    if ($log) { Copy-Item $log.FullName (Join-Path $root "$Build\windows-frontend.log") }
    if ($text -notmatch '\[EasyMatrix\] 1\.0\.0 loaded' -or $text -notmatch 'Startup complete') {
        throw 'OBS frontend did not finish startup with EasyMatrix 1.0 initialized'
    }
    Write-Output 'PASS OBS frontend initialized the EasyMatrix 1.0 dock from the new portable plugin layout'
} finally {
    $process.Refresh()
    if (-not $process.HasExited) { Stop-Process -Id $process.Id }
}
