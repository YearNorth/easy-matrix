# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Giordano Fiacchini
# Launch tests in the logged-in desktop, not Parallels' disconnected service desktop.
param([switch]$Frontend, [string]$PackageZip = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$explorer = Get-CimInstance Win32_Process -Filter "name='explorer.exe'" | Select-Object -First 1
if (-not $explorer) { throw 'No interactive Windows desktop is logged in' }
$owner = Invoke-CimMethod -InputObject $explorer -MethodName GetOwner
$account = "$($owner.Domain)\$($owner.User)"
$name = 'EasyMatrix-release-validation-' + [guid]::NewGuid()
$script = if ($Frontend) { Join-Path $PSScriptRoot 'windows-frontend-smoke.ps1' } else { Join-Path $PSScriptRoot 'windows-validation.ps1' }
$arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$script`""
if (-not $Frontend) { $arguments += ' -Harness' }
if ($PackageZip) { $arguments += " -PackageZip `"$PackageZip`"" }
$action = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument $arguments
$principal = New-ScheduledTaskPrincipal -UserId $account -LogonType Interactive -RunLevel Limited
$settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 5)
try {
    Register-ScheduledTask -TaskName $name -Action $action -Principal $principal -Settings $settings | Out-Null
    Start-ScheduledTask -TaskName $name
    Write-Output "Running in $account session $($explorer.SessionId)"
    Start-Sleep -Seconds 4
    $deadline = (Get-Date).AddMinutes(4)
    while ((Get-ScheduledTask $name).State -eq 'Running' -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 2 }
    $result = (Get-ScheduledTaskInfo $name).LastTaskResult
    Write-Output "Interactive test exit code: $result"
    if ($result -ne 0) { throw "Interactive validation failed ($result): inspect build-release-win logs" }
} finally {
    if ((Get-ScheduledTask $name -ErrorAction SilentlyContinue).State -ne 'Running') {
        Unregister-ScheduledTask -TaskName $name -Confirm:$false -ErrorAction SilentlyContinue
    }
}
