<#
  ps5-native-app-boilerplate - Windows build entry point.
  Copyright (C) 2026 BlackBearReloaded
  SPDX-License-Identifier: GPL-3.0-or-later

  Runs the canonical Linux/WSL build so both host entry points share one
  metadata parser and one packaging pipeline.
#>

#requires -Version 5.1
$ErrorActionPreference = "Stop"

function Fail([string]$Message) {
    throw "ps5-native-app-boilerplate: $Message"
}

function Convert-ToWslPath([string]$Path) {
    $absolute = [IO.Path]::GetFullPath($Path)
    if ($absolute -notmatch '^([A-Za-z]):\\(.*)$') {
        Fail "The repository must be on a Windows drive visible to WSL."
    }
    return "/mnt/$($Matches[1].ToLowerInvariant())/$($Matches[2].Replace('\', '/'))"
}

if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
    Fail "WSL was not found. Install WSL and a Linux distribution first."
}

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$paramPath = Join-Path $root "sce_sys/param.json"
$licenseCpp = Join-Path $root "opengl-ui/ps5/src/tv_license.cpp"
if ((Test-Path $paramPath) -and (Test-Path $licenseCpp)) {
    $paramJson = Get-Content -Path $paramPath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($paramJson.contentVersion -match '^(\d+)\.(\d+)\.(\d+)$') {
        $semver = "$([int]$Matches[1]).$([int]$Matches[2]).$([int]$Matches[3])"
        $cppText = Get-Content -Path $licenseCpp -Raw -Encoding UTF8
        $updated = [regex]::Replace($cppText, 'constexpr const char \*kAppVersion = "[^"]*";', "constexpr const char *kAppVersion = `"$semver`";")
        $updated = [regex]::Replace($updated, 'constexpr const char \*kUserAgent = "ApazPlayer/[^"]* PS5";', "constexpr const char *kUserAgent = `"ApazPlayer/$semver PS5`";")
        if ($updated -ne $cppText) {
            [IO.File]::WriteAllText($licenseCpp, $updated, [Text.UTF8Encoding]::new($false))
            Write-Host "Synced tv_license.cpp version to $semver (from sce_sys/param.json)"
        }
    }
}

$build = Join-Path $root "tools/build.sh"
$arguments = @("--exec", "env")
foreach ($name in @(
        "APP_DEFINITIONS",
        "APP_INCLUDE_PATHS",
        "APP_STATIC_ARCHIVES",
        "APP_RUNTIME_MODULES",
        "PACBREW_PACKAGES",
        "PACBREW_INCLUDE_PATHS",
        "PACBREW_STATIC_ARCHIVES")) {
    $value = [Environment]::GetEnvironmentVariable($name)
    if ($null -ne $value) {
        $arguments += "${name}=$value"
    }
}
$arguments += @("bash", (Convert-ToWslPath $build))
& wsl.exe @arguments
if ($LASTEXITCODE -ne 0) {
    Fail "The WSL build failed."
}
