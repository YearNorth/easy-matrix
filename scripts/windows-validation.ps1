# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
param([switch]$Inventory, [switch]$Harness, [string]$OBSRoot = "$env:ProgramFiles\obs-studio", [string]$Build = 'build-release-win', [string]$PackageZip = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if ($Inventory) {
    Write-Output "OS architecture: $([Runtime.InteropServices.RuntimeInformation]::OSArchitecture)"
    Write-Output "OBS installed: $(Test-Path "$OBSRoot\bin\64bit\obs64.exe")"
    Write-Output ((Get-Item "$OBSRoot\bin\64bit\obs64.exe").VersionInfo.FileVersion)
    Get-Process explorer -ErrorAction SilentlyContinue | ForEach-Object { Write-Output "Explorer PID=$($_.Id), session=$($_.SessionId)" }
    Get-Process obs64 -ErrorAction SilentlyContinue | Select-Object Id, Path
    Get-ChildItem "$env:ProgramFiles" -Directory | Where-Object Name -Match 'OBS'
    Get-ChildItem $OBSRoot -Recurse -Filter '*d3d11*' | Select-Object FullName
    exit 0
}
if (-not (Test-Path "$OBSRoot\bin\64bit\obs64.exe")) { throw "OBS not found: $OBSRoot" }
$temporary = Join-Path $env:TEMP ('EasyMatrix-validation-' + [guid]::NewGuid())
New-Item -ItemType Directory $temporary | Out-Null
$env:PATH = "$OBSRoot\bin\64bit;$env:PATH"
$platform = Get-ChildItem $OBSRoot -Filter qwindows.dll -Recurse | Select-Object -First 1
if (-not $platform) { throw 'Qt Windows platform plugin not found' }
$env:QT_PLUGIN_PATH = Split-Path (Split-Path $platform.FullName -Parent) -Parent
$env:EASY_MATRIX_OBS_ROOT = $OBSRoot
$log = Join-Path $root "$Build\windows-runtime.log"
"OBS: $OBSRoot; OS architecture: $([Runtime.InteropServices.RuntimeInformation]::OSArchitecture)" | Set-Content -Encoding Unicode $log
foreach ($name in @('matrix-config-tests', 'matrix-routing-tests', 'matrix-config-stress-tests')) {
    $executable = Join-Path $temporary "$name.exe"
    Copy-Item (Join-Path $root "$Build\$name.exe") $executable
    & $executable 2>&1 | Tee-Object -FilePath $log -Append
    if ($LASTEXITCODE -ne 0) { throw "$name failed ($LASTEXITCODE)" }
}
if ($Harness) {
    Copy-Item (Join-Path $root "$Build\matrix-harness.exe") $temporary
    if ($PackageZip) {
        if (-not [IO.Path]::IsPathRooted($PackageZip)) { $PackageZip = Join-Path $root $PackageZip }
        Expand-Archive $PackageZip (Join-Path $temporary 'package')
        $packaged = Get-ChildItem (Join-Path $temporary 'package') -Recurse -Filter easy-matrix.dll
        if (@($packaged).Count -ne 1) { throw 'Expected exactly one DLL in the release package' }
        Copy-Item $packaged.FullName $temporary
    } else {
        Copy-Item (Join-Path $root "$Build\easy-matrix.dll") $temporary
    }
    Get-FileHash (Join-Path $temporary 'easy-matrix.dll') -Algorithm SHA256 | Format-List | Out-String | Add-Content -Encoding Unicode $log
    $stdout = Join-Path $root "$Build\windows-harness.log"
    $stderr = Join-Path $root "$Build\windows-harness-stderr.log"
    $process = Start-Process (Join-Path $temporary 'matrix-harness.exe') -WorkingDirectory "$OBSRoot\bin\64bit" `
        -ArgumentList @('--self-test', '--verify-plugin', (Join-Path $temporary 'easy-matrix.dll')) `
        -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    $null = $process.Handle
    if (-not $process.WaitForExit(180000)) {
        Stop-Process -Id $process.Id
        throw 'Harness timed out after 180 seconds'
    }
    Get-Content $stdout
    Get-Content $stderr
    $text = Get-Content $stdout -Raw
    if ($text -notmatch 'Allocations left after shutdown:' -or $text -match '(?m)^FAIL ') { throw 'Harness did not complete all checks successfully' }
    if ($null -ne $process.ExitCode -and $process.ExitCode -ne 0) { throw "Harness failed ($($process.ExitCode))" }
}
Write-Output "Runtime test files: $temporary"
