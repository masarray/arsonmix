# SPDX-License-Identifier: AGPL-3.0-only
# Build-time only; installed runtime does not install Brave.
param([Parameter(Mandatory=$true)][string]$WorkDirectory)
$ErrorActionPreference = 'Stop'
if ((git rev-parse HEAD).Trim() -cne $env:EXPECTED_SOURCE_SHA) { throw 'Source checkout mismatch' }
$work = $WorkDirectory
New-Item -ItemType Directory $work | Out-Null
$installer = Join-Path $work 'BraveBrowserStandaloneSilentSetup.exe'
$catalog = Join-Path $work 'catalog.json'
$profile = Join-Path $work 'reference'
$output = Join-Path $work 'compiled-input'
curl.exe --fail --silent --show-error --location --proto '=https' --proto-redir '=https' --connect-timeout 12 --max-time 180 --output $installer 'https://github.com/brave/brave-browser/releases/download/v1.101.67/BraveBrowserStandaloneSilentSetup.exe'
if ($LASTEXITCODE -ne 0) { throw 'Official release download failed' }
if ((Get-FileHash $installer -Algorithm SHA256).Hash -ine '6544386e14d53d54b4c029c4ce80d8c2f1eb74095df029fea5c8a1880ae6af21') { throw 'Official release checksum mismatch' }
if ((Get-AuthenticodeSignature $installer).Status -ne 'Valid') { throw 'Official installer signature not valid' }
curl.exe --fail --silent --show-error --location --proto '=https' --proto-redir '=https' --connect-timeout 12 --max-time 30 --output $catalog 'https://raw.githubusercontent.com/brave/adblock-resources/70528df4d81c381d5b8073eabe52f3a9ef64489c/filter_lists/list_catalog.json'
if ($LASTEXITCODE -ne 0) { throw 'Official catalog download failed' }
$setup = Start-Process $installer -Wait -PassThru
if ($setup.ExitCode -ne 0) { throw "Official installer exit $($setup.ExitCode)" }
$roots = @($env:ProgramFiles, ${env:ProgramFiles(x86)}, $env:LOCALAPPDATA) | Where-Object { $_ }
$browser = $roots | ForEach-Object { Join-Path $_ 'BraveSoftware/Brave-Browser/Application/brave.exe' } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (!$browser) { throw 'Brave binary not installed' }
if ((Get-Item -LiteralPath $browser).VersionInfo.ProductVersion -notmatch '(?:^|\.)101\.67(?:$|[^0-9])') { throw 'Installed Brave version mismatch' }
$p = Start-Process -FilePath $browser -ArgumentList ('--user-data-dir="' + $profile + '" --no-first-run --no-default-browser-check about:blank') -PassThru
try {
  $ready = $false
  $script = Join-Path $PSScriptRoot 'capture_brave_reference_profile.py'
  for ($i = 0; $i -lt 30; $i++) {
    python $script $profile $catalog $output
    if ($LASTEXITCODE -eq 0) { $ready = $true; break }
    if ($LASTEXITCODE -ne 75) { throw 'Official profile input rejected' }
    Start-Sleep -Seconds 5
  }
  if (!$ready) { throw 'Brave did not install all expected filter components in 150 seconds' }
} finally {
  Stop-Process -Id $p.Id -ErrorAction SilentlyContinue
}

Copy-Item -LiteralPath $catalog -Destination (Join-Path $output 'catalog.json')
$manifest = Join-Path $output 'profile.json'
$manifestHash = (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash.ToLowerInvariant()
$archive = Join-Path $work 'AD-FILTER-SOURCES.zip'
python (Join-Path $PSScriptRoot 'admit_signed_brave_profile.py') $output $manifestHash $archive
if ($LASTEXITCODE -ne 0) { throw 'Official profile source admission failed' }
Add-Content -LiteralPath $env:GITHUB_ENV "ARMIX_BRAVE_DOCUMENT_PROFILE=$manifest"
Add-Content -LiteralPath $env:GITHUB_ENV "ARMIX_BRAVE_DOCUMENT_PROFILE_SHA256=$manifestHash"
Add-Content -LiteralPath $env:GITHUB_ENV "ARMIX_BRAVE_PROFILE_ARCHIVE=$archive"
