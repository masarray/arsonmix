# SPDX-License-Identifier: AGPL-3.0-only
# Mirrors the dedicated FIELD lane CMS recipient; never uploads plaintext.
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if($env:GITHUB_ACTIONS -cne 'true' -or $env:GITHUB_REPOSITORY -cne 'masarray/arsonmix' -or
   $env:GITHUB_REF_NAME -cne 'qualification/m9-beta-windows-rc' -or
   $env:ARMIX_RELEASE_TAG -or [string]::IsNullOrWhiteSpace($env:RUNNER_TEMP)){
    throw 'Private RC packaging requires the dedicated runner and untagged branch'
}
$actual=(git rev-parse HEAD).Trim()
if($LASTEXITCODE -ne 0 -or $actual -cne $env:GITHUB_SHA){throw 'M9 RC source mismatch'}
$build=Get-Content -LiteralPath 'dist/BUILD_PROVENANCE.json' -Raw | ConvertFrom-Json
$setup=Get-Content -LiteralPath 'installer-output/INSTALLER_PROVENANCE.json' -Raw | ConvertFrom-Json
$app=Join-Path 'dist' $build.executable
$installer='installer-output/ArSonMix-Windows-x64-Setup-Preview.exe'
$version='0.5.0-beta.0'
$appHash=(Get-FileHash -LiteralPath $app -Algorithm SHA256).Hash.ToLowerInvariant()
$installerHash=(Get-FileHash -LiteralPath $installer -Algorithm SHA256).Hash.ToLowerInvariant()
if($build.sourceCommit -cne $actual -or $setup.sourceCommit -cne $actual -or
   $setup.appVersion -cne $version -or $appHash -cne $build.exeSha256 -or
   $appHash -cne $setup.guiSha256 -or $installerHash -cne $setup.installerSha256){
    throw 'RC cannot seal mismatched application and installer'
}
$fullCTest=Get-Content -LiteralPath 'm9-beta-rc-ctest.txt' -Raw
$installEvidence=Get-Content -LiteralPath 'm9-beta-windows-installation.txt'
if($fullCTest -notmatch '100% tests passed, 0 tests failed out of ([1-9][0-9]*)' -or
   $installEvidence -notcontains 'M9_GENUINE_34_UPGRADE_PASS' -or
   $installEvidence -notcontains 'M9_GENUINE_34_ROLLBACK_PASS'){
    throw 'Cannot seal RC until full CTest and genuine installer gates pass'
}
$testCount=[int]$Matches[1]
$root=Join-Path $env:RUNNER_TEMP ('arsonmix-private-rc-'+[guid]::NewGuid().ToString('N'))
$payload=Join-Path $root 'payload'
[IO.Directory]::CreateDirectory($payload) | Out-Null
try{
    $portable=Join-Path $payload 'Portable'
    Copy-Item -LiteralPath 'dist' -Destination $portable -Recurse
    $portableExe=Join-Path $portable $build.executable
    Copy-Item -LiteralPath $installer -Destination (Join-Path $payload 'ArSonMix-v0.5.0-beta.0-RC-Windows-x64-Setup.exe')
    Copy-Item -LiteralPath 'av-source/LICENSE' -Destination (Join-Path $portable 'AntiVals-LICENSE.txt')
    @(
        'Private ArSonMix Windows Release Candidate v0.5.0-beta.0. Not a public release.'
        "Mixer exact source and build scripts: https://github.com/masarray/arsonmix/tree/$actual"
        'AntiVals exact source: https://github.com/masarray/antivals/tree/91fc3db70b5ba1d628a1979965f3864937f241d0'
        'Use a separate Portable folder and avoid running two apps against the same audio device.'
    ) | Set-Content -LiteralPath (Join-Path $payload 'READ-ME-RC.txt') -Encoding utf8
    if((Get-FileHash -LiteralPath $portableExe -Algorithm SHA256).Hash.ToLowerInvariant() -cne $appHash){
        throw 'RC Portable executable changed after verification'
    }
    $receipt=[ordered]@{
        sourceCommit=$actual; version=$version; publicRelease=$false
        exeSha256=$appHash; installerSha256=$installerHash; ctestCount=$testCount
        guiFieldSource='d25ac4856387c819454c7d83ec05dd455aae9821'
        guiResources=[int]$build.approvedGuiResourceCount
        genuineAlpha34UpgradeRollback=$true
    }
    $receipt | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $payload 'RC-PROVENANCE.json') -Encoding utf8
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $plain=Join-Path $root 'private-rc.zip'
    [IO.Compression.ZipFile]::CreateFromDirectory($payload,$plain)
    Add-Type -AssemblyName 'System.Security.Cryptography.Pkcs'
    $der=[Convert]::FromBase64String((Get-Content 'config/m9-owner-field-recipient.cer.b64' -Raw))
    $certificate=[Security.Cryptography.X509Certificates.X509Certificate2]::new($der)
    $content=[Security.Cryptography.Pkcs.ContentInfo]::new([IO.File]::ReadAllBytes($plain))
    $aes256=[Security.Cryptography.Pkcs.AlgorithmIdentifier]::new([Security.Cryptography.Oid]::new('2.16.840.1.101.3.4.1.42'))
    $sealed=[Security.Cryptography.Pkcs.EnvelopedCms]::new($content,$aes256)
    $sealed.Encrypt([Security.Cryptography.Pkcs.CmsRecipient]::new($certificate))
    $out=Join-Path (Get-Location).Path 'M9-Owner-RC.cms'
    [IO.File]::WriteAllBytes($out,$sealed.Encode())
    $receipt['zipSha256']=(Get-FileHash -LiteralPath $plain -Algorithm SHA256).Hash.ToLowerInvariant()
    $receipt['sealedSha256']=(Get-FileHash -LiteralPath $out -Algorithm SHA256).Hash.ToLowerInvariant()
    $receipt | ConvertTo-Json | Set-Content -LiteralPath 'M9-Owner-RC-RECEIPT.json' -Encoding utf8
    Write-Host "M9_OWNER_RC_SEALED version=$version source=$actual CTest=$testCount"
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force
}
