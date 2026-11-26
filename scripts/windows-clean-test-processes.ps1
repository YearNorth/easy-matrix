# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
# Only disposable OBS copies created by windows-frontend-smoke.ps1 are eligible.
$ErrorActionPreference = 'Stop'
Get-CimInstance Win32_Process -Filter "name='obs64.exe'" | ForEach-Object {
    if ($_.ExecutablePath -match '\\Temp\\EasyMatrix-OBS-smoke-[0-9a-f-]+\\bin\\64bit\\obs64\.exe$') {
        & taskkill.exe /PID $_.ProcessId /T /F
        Write-Output "Stopped disposable test instance $($_.ProcessId)"
    }
}
