# SPDX-License-Identifier: AGPL-3.0-only
# Encode one unmodified release bundle to owner + separately scoped publisher.
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if ($env:GITHUB_ACTIONS -cne 'true' -or $env:GITHUB_EVENT_NAME -cne 'workflow_dispatch' -or
    $env:GITHUB_REPOSITORY -cne 'masarray/arsonmix' -or
    $env:ARMIX_RELEASE_TAG -cnotmatch '^v([0-9]+\.[0-9]+\.[0-9]+-alpha\.[0-9]+|0\.5\.0-beta\.1)$' -or
    $env:GITHUB_REF -cne "refs/heads/releases/alpha/$env:ARMIX_RELEASE_TAG" -or
    $env:GITHUB_WORKFLOW_REF -cne "masarray/arsonmix/.github/workflows/alpha-preview-publish.yml@$env:GITHUB_REF" -or
    $env:GITHUB_SHA -cne (git rev-parse HEAD).Trim()) {
    throw 'Escrow requires an exact admitted protected release source'
}
if ([string]::IsNullOrWhiteSpace($env:PUBLISHER_CMS_CERT_DER_B64)) {
    throw 'No approved publisher certificate configured; no unencrypted draft will be uploaded'
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -AssemblyName System.Security.Cryptography.Pkcs
$plain=Join-Path $env:RUNNER_TEMP 'arsonmix-candidate-plaintext.zip'
$dir=New-Item -ItemType Directory -Path escrow
try {
    [IO.Compression.ZipFile]::CreateFromDirectory((Resolve-Path -LiteralPath release).Path,$plain)
    python scripts/release_candidate_escrow.py receipt --tag $env:ARMIX_RELEASE_TAG --sha $env:GITHUB_SHA --run-id $env:GITHUB_RUN_ID --path release --payload $plain --output escrow/candidate-receipt.json
    if($LASTEXITCODE -ne 0){throw 'Candidate release evidence cannot be sealed'}
    $owner=[Convert]::FromBase64String((Get-Content 'config/m9-owner-field-recipient.cer.b64' -Raw))
    $publisher=[Convert]::FromBase64String($env:PUBLISHER_CMS_CERT_DER_B64)
    $owners=[Security.Cryptography.X509Certificates.X509Certificate2]::new($owner)
    $publish=[Security.Cryptography.X509Certificates.X509Certificate2]::new($publisher)
    if($owners.Thumbprint -ceq $publish.Thumbprint){throw 'Escrow requires separate owner and publisher recipients'}
    $recipients=[Security.Cryptography.Pkcs.CmsRecipientCollection]::new()
    [void]$recipients.Add([Security.Cryptography.Pkcs.CmsRecipient]::new($owners))
    [void]$recipients.Add([Security.Cryptography.Pkcs.CmsRecipient]::new($publish))
    $content=[Security.Cryptography.Pkcs.ContentInfo]::new([IO.File]::ReadAllBytes($plain))
    $aes=[Security.Cryptography.Pkcs.AlgorithmIdentifier]::new([Security.Cryptography.Oid]::new('2.16.840.1.101.3.4.1.42'))
    $cms=[Security.Cryptography.Pkcs.EnvelopedCms]::new($content,$aes)
    $cms.Encrypt($recipients)
    [IO.File]::WriteAllBytes((Join-Path $dir.FullName 'candidate.cms'),$cms.Encode())
} finally {
    Remove-Item -LiteralPath $plain -Force -ErrorAction SilentlyContinue
}
