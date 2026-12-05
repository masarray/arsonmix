# SPDX-License-Identifier: AGPL-3.0-only
# Owner-local FIELD package. Deliberately no upload or distribution operation.
param([string] $OutputDir = "dist")
Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$pinDefinition = [regex]::Match((Get-Content cmake/AntiValsNative.cmake -Raw), '(?m)^set\(ARMIX_ANTIVALS_PIN "([0-9a-f]{40})"\)[ \t]*\r?$')
if (-not $pinDefinition.Success) { throw "Missing exact AntiVals source pin." }
$pin = $pinDefinition.Groups[1].Value
if (Test-Path -LiteralPath $OutputDir) { throw "Use a fresh output directory; existing owner files will not be overwritten." }
$cache = Get-Content build/CMakeCache.txt -Raw
if ($cache -notmatch '(?m)^ARMIX_NATIVE_ANTIVALS_CANDIDATE:BOOL=ON\s*$') { throw "Build must explicitly enable AntiVals." }
$sourceEntry = [regex]::Match($cache, '(?m)^ANTIVALS_ROOT:(?:PATH|FILEPATH|UNINITIALIZED)=([^\r\n]+)')
if (-not $sourceEntry.Success) { throw "Missing AntiVals source checkout in CMake cache." }
$antiValsRoot = $sourceEntry.Groups[1].Value.Trim()
$actualSource = (& git -C $antiValsRoot rev-parse HEAD)
if ($LASTEXITCODE -ne 0 -or $actualSource -ne $pin) { throw "AntiVals package source SHA mismatch." }
& git -C $antiValsRoot diff --quiet HEAD -- LICENSE README.md
if ($LASTEXITCODE -ne 0) { throw "AntiVals package license or scope notice changed." }
$licenseHash = (Get-FileHash -LiteralPath (Join-Path $antiValsRoot "LICENSE") -Algorithm SHA256).Hash.ToLowerInvariant()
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
$manifest | Add-Member -NotePropertyName antiValsSourceCommit -NotePropertyValue $pin
$manifest | Add-Member -NotePropertyName antiValsLicenseSha256 -NotePropertyValue $licenseHash
$manifest | Add-Member -NotePropertyName antiValsCatalogIdentity -NotePropertyValue "armix.builtin.antivals.v1"
$manifest.fatStatus = "FIELD_PREVIEW_FULL_CTEST_NOT_RUN"
$manifest.note = "Owner-local qualification only; no approval to publish this binary. Physical ASIO, listening and full product FAT pending."
$manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifestPath -Encoding utf8
if (-not $env:RUNNER_TEMP) { $env:RUNNER_TEMP = [IO.Path]::GetTempPath() }
& ./scripts/verify_native_windows_artifact.ps1 -OutputDir $OutputDir
Write-Host "M8_OWNER_FIELD_PACKAGE_VERIFIED $OutputDir"
