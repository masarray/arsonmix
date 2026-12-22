# SPDX-License-Identifier: AGPL-3.0-only
# Requires only Windows PowerShell 5.1 or PowerShell 7. Does not install or launch anything.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$TrustedCefDirectory,
    [Parameter(Mandatory)][string]$BridgeZip,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)][string]$ExpectedSource,
    [Parameter(Mandatory)][string]$ExpectedManifestSha256
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$Sdk = 'fe7827c942d14b1871d21b25cc787650bfa8eb4c3f4b4f9e50a5c8b66642936e'
$Manifest = 'CEF_RUNTIME_PROVENANCE.json'
$FixedBridge = @('ArSonBrowser.dll','AD-FILTER-NOTICES.txt','AD-FILTER-SOURCES.zip')
$Required = @('ArSonBrowser.dll','ArSonBrowser.exe','libcef.dll','icudtl.dat','resources.pak','CEF-LICENSE.txt')

function Assert-PlainPath([string]$Path, [bool]$Directory) {
    $item = Get-Item -LiteralPath $Path -Force
    if (($item -is [IO.DirectoryInfo]) -ne $Directory) { throw "Unexpected path type: $Path" }
    while ($null -ne $item) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Link or junction is not allowed: $($item.FullName)" }
        if ($item -is [IO.DirectoryInfo]) { $item = $item.Parent } else { $item = $item.Directory }
    }
}
function Assert-MemberName([string]$Name) {
    foreach ($part in $Name.Split('/')) {
        if ($part -cnotmatch '^[A-Za-z0-9_][A-Za-z0-9_.-]*$' -or $part.EndsWith('.') -or
            $part -match '^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(\.|$)') {
            throw "Invalid runtime member: $Name"
        }
    }
}
function Assert-Hash([string]$Path, [string]$Hash) {
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash -ine $Hash) {
        throw "SHA-256 mismatch: $Path"
    }
}
function Write-Entry($Entry, [string]$Path) {
    $inputStream = $Entry.Open()
    try {
        $outputStream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew)
        try { $inputStream.CopyTo($outputStream) } finally { $outputStream.Dispose() }
    } finally { $inputStream.Dispose() }
}

if ($ExpectedSource -notmatch '^[a-f0-9]{40}$' -or $ExpectedManifestSha256 -notmatch '^[a-f0-9]{64}$') {
    throw 'Use the exact source commit and manifest SHA-256 from trusted CI.'
}
$cef = [IO.Path]::GetFullPath($TrustedCefDirectory)
$zip = [IO.Path]::GetFullPath($BridgeZip)
$out = [IO.Path]::GetFullPath($OutputDirectory)
$parent = [IO.Path]::GetDirectoryName($out)
Assert-PlainPath $cef $true
Assert-PlainPath $parent $true
Assert-PlainPath $zip $false
if ((Test-Path -LiteralPath $out) -or $out.StartsWith($cef.TrimEnd([char[]]@('\','/')) + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Choose a fresh destination outside the existing runtime.'
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead($zip)
$stage = Join-Path $parent ('.browser-runtime-' + [Guid]::NewGuid().ToString('N'))
try {
    $entries = @{}
    $total = [long]0
    foreach ($entry in $archive.Entries) {
        if ($entry.FullName -cnotmatch '^BrowserRuntime/([A-Za-z0-9_.-]+)$') { throw 'Unexpected bridge archive path.' }
        $mode = ($entry.ExternalAttributes -shr 16) -band 0xF000
        if ($mode -ne 0 -and $mode -ne 0x8000) { throw 'Nonregular bridge archive entry.' }
        $name = $Matches[1]
        if (($name -cne $Manifest -and $FixedBridge -cnotcontains $name) -or $entries.ContainsKey($name)) {
            throw "Unexpected or duplicate bridge member: $name"
        }
        $total += $entry.Length
        if ($total -gt 128MB) { throw 'Bridge archive exceeds size limit.' }
        $entries.Add($name, $entry)
    }
    if (!$entries.ContainsKey($Manifest) -or $entries[$Manifest].Length -gt 256KB) { throw 'Invalid bridge manifest.' }
    [IO.Directory]::CreateDirectory($stage) | Out-Null
    $manifestPath = Join-Path $stage $Manifest
    Write-Entry $entries[$Manifest] $manifestPath
    Assert-Hash $manifestPath $ExpectedManifestSha256
    $proof = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($proof.sourceCommit -ine $ExpectedSource -or $proof.sdkSha256 -cne $Sdk) { throw 'Wrong SDK or exact source.' }
    $inventory = @{}
    foreach ($member in $proof.files.PSObject.Properties) {
        $name = $member.Name
        Assert-MemberName $name
        if ($name -ieq $Manifest -or $inventory.ContainsKey($name) -or $member.Value -cnotmatch '^[a-f0-9]{64}$') {
            throw 'Malformed trusted inventory.'
        }
        if ($FixedBridge -icontains $name -and $FixedBridge -cnotcontains $name) { throw 'Invalid bridge member spelling.' }
        $inventory.Add($name, $member.Value)
    }
    if ($inventory.Count -gt 800 -or -not ($inventory.Keys -cmatch '^locales/[^/]+\.pak$')) { throw 'Incomplete CEF inventory.' }
    foreach ($name in $Required) { if (!$inventory.ContainsKey($name)) { throw "Missing runtime file: $name" } }
    foreach ($name in $entries.Keys) {
        if ($name -cne $Manifest -and !$inventory.ContainsKey($name)) { throw "Unexpected bridge file: $name" }
    }
    foreach ($name in $inventory.Keys) {
        $relative = $name.Replace('/', [IO.Path]::DirectorySeparatorChar)
        $target = Join-Path $stage $relative
        [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
        if ($FixedBridge -ccontains $name) {
            if (!$entries.ContainsKey($name)) { throw "Missing bridge file: $name" }
            Write-Entry $entries[$name] $target
        } else {
            $source = Join-Path $cef $relative
            Assert-PlainPath $source $false
            [IO.File]::Copy($source, $target, $false)
        }
        Assert-Hash $target $inventory[$name]
    }
    # Same-volume move to an absent destination; never replace an existing runtime.
    [IO.Directory]::Move($stage, $out)
    Write-Output "BROWSER_RUNTIME_BRIDGE_VERIFIED $ExpectedSource $out"
} finally {
    $archive.Dispose()
    if ([IO.Directory]::Exists($stage)) { [IO.Directory]::Delete($stage, $true) }
}
