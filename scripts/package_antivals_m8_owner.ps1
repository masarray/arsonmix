# SPDX-License-Identifier: AGPL-3.0-only
# Owner-local FIELD package. Deliberately no upload or distribution operation.
param([string] $OutputDir = "dist")
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$pin = "b7aacb173cc86cdea12c67db41c26e16a89bf2d5"
if (Test-Path -LiteralPath $OutputDir) { throw "Use a fresh output directory; existing owner files will not be overwritten." }
$cache = Get-Content build/CMakeCache.txt -Raw
if ($cache -notmatch '(?m)^ARMIX_NATIVE_ANTIVALS_CANDIDATE:BOOL=ON\s*$') { throw "Build must explicitly enable AntiVals." }
$exe = "build/ARMixConsole_artefacts/Release/AR MIX Studio.exe"
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Actual ARMixConsole GUI executable missing." }
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $exe).Path)
$embedded = [Text.Encoding]::UTF8.GetString($bytes)
if (-not $embedded.Contains("armix.builtin.antivals.v1")) { throw "Compiled native AntiVals catalog identity missing." }
& ./scripts/package_native_windows.ps1 -BuildDir build -OutputDir $OutputDir
& python scripts/factoryfx_release_bundle.py stage --lock config/factoryfx-approved-releases.json --output $OutputDir --best-effort
if ($LASTEXITCODE -ne 0) { throw "FactoryFX stage failed." }
$manifestPath = Join-Path $OutputDir "BUILD_PROVENANCE.json"
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
$manifest | Add-Member -NotePropertyName antiValsCoreCommit -NotePropertyValue $pin
$manifest | Add-Member -NotePropertyName antiValsCatalogIdentity -NotePropertyValue "armix.builtin.antivals.v1"
$manifest.fatStatus = "FIELD_PREVIEW_FULL_CTEST_NOT_RUN"
$manifest.note = "Owner-local M8 audition; no combined-binary distribution grant asserted. Physical ASIO, listening and full product FAT pending."
$manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath -Encoding utf8
if (-not $env:RUNNER_TEMP) { $env:RUNNER_TEMP = [IO.Path]::GetTempPath() }
& ./scripts/verify_native_windows_artifact.ps1 -OutputDir $OutputDir
Write-Host "M8_OWNER_FIELD_PACKAGE_VERIFIED $OutputDir"
