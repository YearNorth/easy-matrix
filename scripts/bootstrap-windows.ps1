# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
# Run in the x64 Native Tools Command Prompt / Developer PowerShell for VS 2022.
# Requires OBS Studio 33.0.1 x64. All generated development files stay in .deps.
param([string]$OBSInstallPath = 'C:\Program Files\obs-studio')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$deps = Join-Path $root '.deps'
New-Item -ItemType Directory -Force $deps | Out-Null
foreach ($tool in @('dumpbin.exe', 'lib.exe', 'tar.exe')) {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
        throw "Missing $tool. Use the x64 Native Tools environment for Visual Studio 2022."
    }
}
foreach ($dll in @('obs.dll', 'obs-frontend-api.dll')) {
    if (-not (Test-Path (Join-Path $OBSInstallPath "bin\64bit\$dll"))) {
        throw "Missing $dll in $OBSInstallPath. Install OBS Studio 33.0.1 x64 first."
    }
}
$temporary = Join-Path ([System.IO.Path]::GetTempPath()) ('easy-matrix-' + [guid]::NewGuid())
New-Item -ItemType Directory $temporary | Out-Null
try {
    $downloads = @(
        @('obs.tar.gz', 'https://codeload.github.com/obsproject/obs-studio/tar.gz/refs/tags/33.0.1',
          '9174ee0e3677c92d0d060bdce4c5d44dfee9fd3afddfb6333f098fd029b8de2b'),
        @('qt.zip', 'https://github.com/obsproject/obs-deps/releases/download/2026-07-15/windows-deps-qt6-2026-07-15-x64.zip',
          '7c7f985711d80467bdc1795b6592275a27d5b0e5a2c7a61db1f2c1d08d6a5579'),
        @('simde.tar.gz', 'https://codeload.github.com/simd-everywhere/simde/tar.gz/refs/tags/v0.8.2',
          'ed2a3268658f2f2a9b5367628a85ccd4cf9516460ed8604eed369653d49b25fb')
    )
    foreach ($download in $downloads) {
        $file = Join-Path $temporary $download[0]
        Write-Host "Downloading $($download[1])"
        Invoke-WebRequest -Uri $download[1] -OutFile $file
        if ((Get-FileHash $file -Algorithm SHA256).Hash.ToLowerInvariant() -ne $download[2]) {
            throw "Checksum mismatch for $($download[0])"
        }
        if ($download[0] -eq 'qt.zip') {
            $qt = Join-Path $deps 'qt6'
            if (Test-Path $qt) { Remove-Item -Recurse -Force $qt }
            Expand-Archive -Path $file -DestinationPath $qt
        } else {
            & tar.exe -xf $file -C $temporary
            if ($LASTEXITCODE -ne 0) { throw "Extraction failed: $file" }
        }
    }
    $obsSource = Join-Path $deps 'obs-src'
    New-Item -ItemType Directory -Force (Join-Path $obsSource 'frontend') | Out-Null
    foreach ($relative in @('libobs', 'frontend\api')) {
        $target = Join-Path $obsSource $relative
        if (Test-Path $target) { Remove-Item -Recurse -Force $target }
        Copy-Item -Recurse (Join-Path $temporary "obs-studio-33.0.1\$relative") $target
    }
    $simde = Join-Path $deps 'simde-0.8.2'
    if (Test-Path $simde) { Remove-Item -Recurse -Force $simde }
    Copy-Item -Recurse (Join-Path $temporary 'simde-0.8.2') $simde
    $libraries = Join-Path $deps 'obs-libs'
    New-Item -ItemType Directory -Force $libraries | Out-Null
    foreach ($name in @('obs', 'obs-frontend-api')) {
        $dll = Join-Path $OBSInstallPath "bin\64bit\$name.dll"
        $exports = & dumpbin.exe /nologo /exports $dll
        if ($LASTEXITCODE -ne 0) { throw "dumpbin failed: $dll" }
        $symbols = @($exports | ForEach-Object {
            if ($_ -match '^\s+\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+(\S+)') { $Matches[1] }
        })
        if ($symbols.Count -lt 10) { throw "Could not extract exports from $dll" }
        $definition = Join-Path $libraries "$name.def"
        @("LIBRARY $name.dll", 'EXPORTS') + $symbols | Set-Content -Encoding ASCII $definition
        & lib.exe /nologo "/def:$definition" /machine:x64 "/out:$(Join-Path $libraries "$name.lib")"
        if ($LASTEXITCODE -ne 0) { throw "Import library generation failed: $name" }
    }
    Write-Host 'SDK ready. Configure with cmake -S . -B build -A x64, then build --config Release.'
} finally {
    Remove-Item -Recurse -Force $temporary
}
