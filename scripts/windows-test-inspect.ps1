# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$location = (Get-Content "$root\build-release-win\windows-frontend-location.txt" -Raw).Trim().Replace('Portable OBS test directory: ', '')
$logs = Get-ChildItem "$location\config\obs-studio\logs\*.txt" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending
if ($logs) {
    Copy-Item $logs[0].FullName "$root\build-release-win\windows-frontend.log"
}
Get-CimInstance Win32_Process -Filter "name='obs64.exe'" | Select-Object ProcessId,SessionId,ExecutablePath | ConvertTo-Json | Set-Content "$root\build-release-win\windows-test-processes.json"
Get-ChildItem $location -Recurse -Filter '*.txt' | Select-Object FullName | ConvertTo-Json | Set-Content "$root\build-release-win\windows-test-files.json"
