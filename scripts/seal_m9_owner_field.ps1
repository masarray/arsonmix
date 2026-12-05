# SPDX-License-Identifier: AGPL-3.0-only
# Use standard CMS EnvelopedData. Only the recipient certificate is in Git.
param([string] $OutputDir = "dist")
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_REF_NAME -ne 'qualification/m9-owner-field') { throw 'Owner-only lane required.' }
$actual = (git rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0 -or $actual -ne $env:GITHUB_SHA) { throw 'Exact owner field source mismatch.' }
$manifest = Get-Content (Join-Path $OutputDir 'BUILD_PROVENANCE.json') -Raw | ConvertFrom-Json
if ($manifest.sourceCommit -ne $actual -or $manifest.fatStatus -ne 'FIELD_PREVIEW_FULL_CTEST_NOT_RUN') {
    throw 'Expected exact FIELD provenance; this artifact is not a public release.'
}
$cache = Get-Content build/CMakeCache.txt -Raw
foreach ($flag in @('ARMIX_NATIVE_ANTIVALS_CANDIDATE','ARMIX_NATIVE_HARMONY_V2_CANDIDATE',
        'ARMIX_SONKU_NATIVE_GUI_PILOT','ARMIX_SONKU_APPROVED_P99_MAIN')) {
    if ($cache -notmatch ('(?m)^'+$flag+':BOOL=ON\s*$')) { throw "Missing integrated feature $flag" }
}
if ($cache -notmatch '(?m)^BUILD_TESTING:BOOL=OFF\s*$') { throw 'Owner Fast Portable must not duplicate full CTest.' }
$exe = Join-Path $OutputDir $manifest.executable
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $exe).Path)
$embedded = [Text.Encoding]::UTF8.GetString($bytes)
foreach ($id in @('armix.builtin.antivals.v1','armix.builtin.harmony-v2.v1','armix.builtin.8d-sonku.v1')) {
    if (-not $embedded.Contains($id)) { throw "Missing compiled catalog identity $id" }
}
$notice = Join-Path $OutputDir 'AntiVals-SOURCE-NOTICE.txt'
Copy-Item -LiteralPath 'av-source/LICENSE' -Destination (Join-Path $OutputDir 'AntiVals-LICENSE.txt')
@(
    'AntiVals owner field audition. Not a public release.'
    "ArSonMix exact source https://github.com/masarray/arsonmix/tree/$actual"
    "AntiVals exact source https://github.com/masarray/antivals/tree/$($manifest.antiValsCoreCommit)"
    "AntiVals LICENSE SHA256: $($manifest.antiValsLicenseSha256)"
) | Set-Content -LiteralPath $notice -Encoding UTF8
if ((Get-FileHash (Join-Path $OutputDir 'AntiVals-LICENSE.txt') -Algorithm SHA256).Hash.ToLowerInvariant() -ne
    $manifest.antiValsLicenseSha256) { throw 'Packaged AntiVals license mismatch.' }

$plain = Join-Path $env:RUNNER_TEMP "ArSonMix-M9-Owner-FIELD-$actual.zip"
[IO.Compression.ZipFile]::CreateFromDirectory((Resolve-Path -LiteralPath $OutputDir).Path,$plain)
$archive = [IO.Compression.ZipFile]::OpenRead($plain)
try {
    if (-not $archive.GetEntry($manifest.executable) -or
        -not $archive.GetEntry('AntiVals-LICENSE.txt') -or
        -not $archive.GetEntry('BUILD_PROVENANCE.json')) { throw 'Owner ZIP payload incomplete.' }
} finally { $archive.Dispose() }
Add-Type -AssemblyName 'System.Security.Cryptography.Pkcs'
$der = [Convert]::FromBase64String((Get-Content 'config/m9-owner-field-recipient.cer.b64' -Raw))
$certificate = [Security.Cryptography.X509Certificates.X509Certificate2]::new($der)
$content = [Security.Cryptography.Pkcs.ContentInfo]::new([IO.File]::ReadAllBytes($plain))
$aes256 = [Security.Cryptography.Pkcs.AlgorithmIdentifier]::new([Security.Cryptography.Oid]::new('2.16.840.1.101.3.4.1.42'))
$sealed = [Security.Cryptography.Pkcs.EnvelopedCms]::new($content,$aes256)
$sealed.Encrypt([Security.Cryptography.Pkcs.CmsRecipient]::new($certificate))
$sealedFile = Join-Path (Get-Location).Path 'ArSonMix-M9-Owner-FIELD.cms'
[IO.File]::WriteAllBytes($sealedFile,$sealed.Encode())
$receipt = @{
    sourceCommit=$actual; antiValsSourceCommit=$manifest.antiValsCoreCommit
    antiValsLicenseSha256=$manifest.antiValsLicenseSha256
    exeSha256=$manifest.exeSha256
    zipSha256=(Get-FileHash -LiteralPath $plain -Algorithm SHA256).Hash.ToLowerInvariant()
    sealedSha256=(Get-FileHash -LiteralPath $sealedFile -Algorithm SHA256).Hash.ToLowerInvariant()
    softwareQualification='FIELD_PREVIEW_FULL_CTEST_NOT_RUN'
    integratedFx=@('AntiVals','Harmony V2','8D-SonKu native SVG')
}
$receipt | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath owner-field-evidence.json -Encoding UTF8
Write-Host "M9_OWNER_FIELD_SEALED source=$actual antivals=$($manifest.antiValsCoreCommit) zip=$($receipt.zipSha256)"
